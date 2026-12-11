#include "tools/vk/vk_capture.hpp"

#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_frame_passes.hpp"
#include "tools/vk/vk_render_device.hpp"
#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_stream.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

// -----------------------------------------------------------------------------
// `--shot`: the presented frame, read back and written as a 32-bit BMP.
//
// The swapchain is a presentable image in PRESENT_SRC_KHR when the frame ends, and
// nothing else is in flight once the driver has called `wait_idle()`. So the copy is
// a one-shot submit of its own -- transition, copy, transition back, fence, wait --
// rather than something woven into the frame's recording: the frame path has one
// frame in flight and no spare semaphore to hand a second submission, and a capture
// is a measurement, not a hot path.
//
// The format is whatever the swapchain was created with and is reported in the shot
// line rather than guessed at: B8G8R8A8 (the usual choice) already matches BMP's
// byte order, R8G8B8A8 needs red and blue swapped, and anything else is refused
// instead of written wrong.
// -----------------------------------------------------------------------------

namespace vk1 {

namespace {

// The bytes of one pixel, in BMP's order (B, G, R, A) for the two formats a
// swapchain realistically picks.
struct ChannelOrder {
    bool swap_red_blue = false;
    const char* name = nullptr;
};

bool bmp_order(VkFormat format, ChannelOrder& out) {
    const char* name = nullptr;
    bool swap = false;
    switch (format) {
    case VK_FORMAT_B8G8R8A8_UNORM: name = "B8G8R8A8_UNORM"; break;
    case VK_FORMAT_B8G8R8A8_SRGB:  name = "B8G8R8A8_SRGB"; break;
    case VK_FORMAT_R8G8B8A8_UNORM: name = "R8G8B8A8_UNORM"; swap = true; break;
    case VK_FORMAT_R8G8B8A8_SRGB:  name = "R8G8B8A8_SRGB"; swap = true; break;
    default: return false;
    }
    out.swap_red_blue = swap;
    out.name = name;
    return true;
}

// A 14-byte file header and a 40-byte info header, then bottom-up rows. 32 bits per
// pixel with BI_RGB, which is the one 32-bit form every reader accepts; the alpha
// byte is written as opaque because BMP ignores it and some viewers show a
// transparent frame as black.
void put_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void put_u32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

bool write_bmp(const char* path, const uint8_t* pixels, uint32_t width, uint32_t height,
               bool swap_red_blue) {
    // 32 bits a pixel is already 4-byte aligned, but the size is computed rather than
    // assumed so a future 24-bit capture does not need this code rewritten.
    const uint32_t row_bytes = ((width * 32u + 31u) / 32u) * 4u;
    const uint32_t pixel_bytes = row_bytes * height;
    const uint32_t file_bytes = 14u + 40u + pixel_bytes;

    std::vector<uint8_t> file;
    file.reserve(file_bytes);
    file.push_back('B');
    file.push_back('M');
    put_u32(file, file_bytes);            // size of the whole file
    put_u16(file, 0);                     // reserved
    put_u16(file, 0);                     // reserved
    put_u32(file, 14u + 40u);             // offset of the pixel data

    put_u32(file, 40u);                   // info header size
    put_u32(file, width);                 // width, signed but positive
    put_u32(file, height);                // height, positive = bottom-up
    put_u16(file, 1);                     // planes
    put_u16(file, 32);                    // bits per pixel
    put_u32(file, 0);                     // BI_RGB, no compression
    put_u32(file, pixel_bytes);           // image size (0 is also legal for BI_RGB)
    put_u32(file, 2835);                  // 72 dpi horizontally
    put_u32(file, 2835);                  // 72 dpi vertically
    put_u32(file, 0);                     // colours in the palette
    put_u32(file, 0);                     // every colour is important

    // The image is top-down in memory and BMP wants bottom-up, so the rows are
    // written in reverse: the first pixel row in the file is the frame's last.
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* row = pixels + static_cast<size_t>(height - 1u - y) * width * 4u;
        for (uint32_t x = 0; x < width; ++x) {
            const uint8_t* p = row + static_cast<size_t>(x) * 4u;
            // BMP order is B, G, R, A. A B8G8R8A8 pixel is already in it; an R8G8B8A8
            // one has its red where the blue belongs. The alpha byte is forced opaque:
            // BI_RGB ignores it, and a viewer that does not can show a 0 as black.
            file.push_back(swap_red_blue ? p[2] : p[0]);
            file.push_back(p[1]);
            file.push_back(swap_red_blue ? p[0] : p[2]);
            file.push_back(255);
        }
        // Re-pad the row. With 32 bits a pixel this never adds anything.
        for (uint32_t written = width * 4u; written < row_bytes; ++written) {
            file.push_back(0);
        }
    }

    std::FILE* handle = std::fopen(path, "wb");
    if (handle == nullptr) {
        std::fprintf(stderr, "vulkan_v1: cannot open %s for the shot\n", path);
        return false;
    }
    const size_t wrote = std::fwrite(file.data(), 1, file.size(), handle);
    std::fclose(handle);
    if (wrote != file.size()) {
        std::fprintf(stderr, "vulkan_v1: short write to %s (%zu of %zu bytes)\n", path, wrote,
                     file.size());
        return false;
    }
    return true;
}

// The frame's passes, drawn once into a fresh frame and read back. `use_cull` is the whole
// difference between the two pictures the A/B compares.
bool draw_and_capture(Context& context, const detail::FramePasses& passes, bool use_cull,
                      const char* path) {
    FrameTarget frame;
    if (!context.begin_frame(frame)) {
        return false;
    }
    detail::FramePasses one = passes;
    one.cmd = frame.cmd;
    one.extent = frame.extent;
    float view_projection[16];
    const float aspect = frame.extent.height > 0
                             ? static_cast<float>(frame.extent.width) /
                                   static_cast<float>(frame.extent.height)
                             : 1.0f;
    detail::view_projection(view_projection, *one.camera, aspect);
    one.view_projection = view_projection;
    one.device->begin_frame(frame);
    // The same whole frame the loop records: world, chain, composite, HUD. The post chain is
    // the run's own, so a shot is the picture the window would have shown.
    detail::draw_full_frame(context, one, frame, use_cull);
    if (!context.end_frame()) {
        return false;
    }
    context.wait_idle();
    return capture_last_frame(context, path);
}

// Ticks the stream until it has no work left, and until that has held for long enough that a
// queue emptying inside one tick does not count. A tick here costs no frame: the world moves and
// nothing is drawn. The count returned is the ticks taken, or minus the cap when it never idled.
int32_t settle_stream(detail::StreamedWorld& stream, const detail::Camera& camera) {
    constexpr int32_t kSteadyTicks = 60;
    constexpr int32_t kMaxTicks = 20000;
    int32_t steady = 0;
    int32_t resident = -1;
    for (int32_t tick = 0; tick < kMaxTicks; ++tick) {
        stream.tick(camera, 0.0);
        // The ring grows and shrinks while the fill runs, and the fill's own "settled" flag is
        // sticky, so the count is what says the world has stopped arriving.
        const int32_t chunks = stream.totals().resident_chunks;
        if (stream.busy() || chunks != resident) {
            steady = 0;
        } else if (++steady >= kSteadyTicks) {
            return tick + 1;
        }
        resident = chunks;
    }
    return -kMaxTicks;
}

} // namespace

bool capture_last_frame(Context& context, const char* path) {
    if (path == nullptr || *path == '\0') {
        return false;
    }
    const VkImage image = context.current_swapchain_image();
    const VkExtent2D extent = context.extent();
    if (image == VK_NULL_HANDLE || extent.width == 0 || extent.height == 0) {
        std::fprintf(stderr, "vulkan_v1: --shot found no presented frame to read back\n");
        return false;
    }
    ChannelOrder order;
    if (!bmp_order(context.color_format(), order)) {
        std::fprintf(stderr,
                     "vulkan_v1: --shot cannot write swapchain format %d as BMP; "
                     "only the 8-bit BGRA/RGBA family is handled\n",
                     static_cast<int>(context.color_format()));
        return false;
    }

    const VkDevice device = context.device();
    VmaAllocator allocator = context.allocator();
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(extent.width) * extent.height * 4u;

    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = bytes;
    buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    // The copy writes it and this code reads it: the sequential-write hint is the
    // wrong one for a buffer the CPU also reads, so host *random* access is asked for.
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT |
                            VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VkBuffer readback = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    VmaAllocationInfo allocation_result{};
    if (vmaCreateBuffer(allocator, &buffer_info, &allocation_info, &readback, &allocation,
                        &allocation_result) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: --shot could not allocate a %llu-byte read-back\n",
                     static_cast<unsigned long long>(bytes));
        return false;
    }

    bool ok = true;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    {
        VkCommandPoolCreateInfo pool_info{};
        pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool_info.queueFamilyIndex = context.graphics_queue_family();
        ok = vkCreateCommandPool(device, &pool_info, nullptr, &pool) == VK_SUCCESS;
    }
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (ok) {
        VkCommandBufferAllocateInfo allocate_info{};
        allocate_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocate_info.commandPool = pool;
        allocate_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate_info.commandBufferCount = 1;
        ok = vkAllocateCommandBuffers(device, &allocate_info, &cmd) == VK_SUCCESS;
    }
    if (ok) {
        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        ok = vkBeginCommandBuffer(cmd, &begin_info) == VK_SUCCESS;
    }
    if (ok) {
        // Out of PRESENT_SRC_KHR and back into it: the image stays presentable for the
        // next acquire, and the driver's layout tracking sees a round trip rather than
        // an image left in a transfer layout.
        VkImageMemoryBarrier to_transfer{};
        to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        to_transfer.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_transfer.image = image;
        to_transfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        to_transfer.srcAccessMask = 0;
        to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &to_transfer);

        VkBufferImageCopy region{};
        region.bufferOffset = 0;
        region.bufferRowLength = 0;    // tightly packed: the extent's own width
        region.bufferImageHeight = 0;  // tightly packed rows
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageOffset = {0, 0, 0};
        region.imageExtent = {extent.width, extent.height, 1};
        vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback, 1,
                               &region);

        VkImageMemoryBarrier back{};
        back.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        back.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        back.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        back.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        back.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        back.image = image;
        back.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        back.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        back.dstAccessMask = 0;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &back);
        ok = vkEndCommandBuffer(cmd) == VK_SUCCESS;
    }
    if (ok) {
        VkFenceCreateInfo fence_info{};
        fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        ok = vkCreateFence(device, &fence_info, nullptr, &fence) == VK_SUCCESS;
    }
    if (ok) {
        VkSubmitInfo submit_info{};
        submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit_info.commandBufferCount = 1;
        submit_info.pCommandBuffers = &cmd;
        ok = vkQueueSubmit(context.queue(), 1, &submit_info, fence) == VK_SUCCESS &&
             vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX) == VK_SUCCESS;
    }

    bool wrote = false;
    if (ok) {
        // The buffer was created with VMA_ALLOCATION_CREATE_MAPPED_BIT, so the pointer
        // the copy landed behind is already ours.
        const uint8_t* pixels = static_cast<const uint8_t*>(allocation_result.pMappedData);
        if (pixels != nullptr) {
            wrote = write_bmp(path, pixels, extent.width, extent.height, order.swap_red_blue);
        } else {
            std::fprintf(stderr, "vulkan_v1: --shot's read-back was not mapped\n");
        }
    } else {
        std::fprintf(stderr, "vulkan_v1: --shot's copy did not complete\n");
        // A failed wait may still leave the command buffer in flight, and the pool is
        // about to be destroyed: idle the device first rather than free a pool the GPU
        // might be reading from.
        context.wait_idle();
    }

    if (fence != VK_NULL_HANDLE) {
        vkDestroyFence(device, fence, nullptr);
    }
    if (pool != VK_NULL_HANDLE) {
        vkDestroyCommandPool(device, pool, nullptr);
    }
    vmaDestroyBuffer(allocator, readback, allocation);

    if (wrote) {
        std::printf("[v1] shot: %s %ux%u %s\n", path, extent.width, extent.height, order.name);
        std::fflush(stdout);
    }
    return wrote;
}

void write_run_shots(Context& context, const detail::FramePasses& passes,
                     uint32_t presented_frames, const char* shot, const char* shot_alt,
                     const char* shot_control, detail::StreamedWorld* stream,
                     bool clock_pinned) {
    // Unpinned, the picture is the frame the run ended on -- the caller's idle wait makes the
    // swapchain image safe to read, which is what it always did. Pinned, it is drawn here, after
    // the stream has stopped changing, so two processes with one --clock are one world.
    const bool fresh = clock_pinned && stream != nullptr &&
                       (shot != nullptr || shot_alt != nullptr || shot_control != nullptr);
    if (fresh) {
        const int32_t ticks = settle_stream(*stream, *passes.camera);
        if (ticks > 0) {
            std::printf("[v1] settle: stream idle after %d ticks, %u surfaces resident, camera"
                        " %.3f %.3f %.3f\n",
                        ticks, passes.device->drawn_surfaces(), passes.camera->x,
                        passes.camera->y, passes.camera->z);
        } else {
            std::fprintf(stderr,
                         "vulkan_v1: --clock's stream still had work after %d ticks; the "
                         "shots are of a world that may still be filling\n", -ticks);
        }
        std::fflush(stdout);
    }
    if (shot != nullptr) {
        if (presented_frames == 0) {
            std::fprintf(stderr, "vulkan_v1: --shot asked for a frame that never presented\n");
        } else if (fresh) {
            draw_and_capture(context, passes, true, shot);
        } else {
            capture_last_frame(context, shot);
        }
    }
    if (shot_control != nullptr) {
        // The control: the same bundle drawn once more with the test ON. It must match `shot`
        // pixel for pixel, or the pair differs for some reason other than culling.
        if (draw_and_capture(context, passes, true, shot_control)) {
            std::printf("[v1] shot-control: %s drawn %u surfaces, cull test on\n", shot_control,
                        passes.device->drawn_surfaces());
            std::fflush(stdout);
        }
    }
    if (shot_alt == nullptr) {
        return;
    }
    if (presented_frames == 0) {
        std::fprintf(stderr, "vulkan_v1: --shot-alt asked for a frame that never presented\n");
        return;
    }
    // The same frame, the same pass list, the same camera, the same clock: the command buffer,
    // the extent and the view-projection are this frame's, and `false` is the cull test off.
    if (draw_and_capture(context, passes, false, shot_alt)) {
        std::printf("[v1] shot-alt: %s drawn %u surfaces, no cull test\n", shot_alt,
                    passes.device->drawn_surfaces());
        std::fflush(stdout);
    }
}

} // namespace vk1
