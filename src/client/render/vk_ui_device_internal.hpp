#ifndef FARLANDS_VK_UI_DEVICE_INTERNAL_HPP
#define FARLANDS_VK_UI_DEVICE_INTERNAL_HPP

// The UI pass's device helpers, shared by vk_ui_device.cpp's three halves: the shader
// loader is base/vk_shader.hpp's, so this header holds what only the
// UI pass uploads -- the staging-buffer image upload and the queue-family pick it needs.

#include "src/client/base/vk_shader.hpp"
#include "src/client/render/vk_context.hpp"

#include <vulkan/vulkan.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

// The batcher's device half, owned by `UiRenderer::device_`: everything `vk_ui.hpp` cannot
// name without a render include. The vertex buffers are one per in-flight slot
// (`Context::kFrameSlots`), host-written every frame; a slot's previous GPU use is fenced
// two frames back (vk_context.hpp's `frame_slot`).
struct UiDevice {
    Context* context = nullptr;
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    // The font's own sampler: linear, because a line of text is drawn at sizes the fixed
    // raster is not (see `vk_ui_device.cpp`).
    VkSampler font_sampler = VK_NULL_HANDLE;
    VkImageView gui_view = VK_NULL_HANDLE;
    VkImage gui_image = VK_NULL_HANDLE;
    VmaAllocation gui_allocation = VK_NULL_HANDLE;
    VkImageView font_view = VK_NULL_HANDLE;
    VkImage font_image = VK_NULL_HANDLE;
    VmaAllocation font_allocation = VK_NULL_HANDLE;
    VkImageView panel_view = VK_NULL_HANDLE;
    // The colour wheel: generated once at create() from ui/colour_wheel.hpp's own math,
    // sampled linearly because a hue ramp wants the blend a NEAREST tap would band.
    VkSampler wheel_sampler = VK_NULL_HANDLE;
    VkImageView wheel_view = VK_NULL_HANDLE;
    VkImage wheel_image = VK_NULL_HANDLE;
    VmaAllocation wheel_allocation = VK_NULL_HANDLE;
    VkImage panel_image = VK_NULL_HANDLE;
    VmaAllocation panel_allocation = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkBuffer vertex_buffer[Context::kFrameSlots] = {};
    VmaAllocation vertex_allocation[Context::kFrameSlots] = {};
    void* mapped[Context::kFrameSlots] = {};
};

// The batch builder's own limit (`vk_ui.cpp`): the vertex buffer has to hold every quad it keeps.
constexpr uint32_t kMaxQuads = 8192;
constexpr uint32_t kVerticesPerQuad = 6;
constexpr const char* kFontPath = "assets/fonts/munro.ttf";
// The raster height the font is built at: the game draws its text at the GUI scale's own size, so
// this is a compromise between the small labels (16 px of em at 2x) and the title's wordmark
// (108 px), with linear sampling smoothing the difference.
constexpr int32_t kFontPixelHeight = 36;
// The inventory screen's atlas: the panel, its 36 slots and the crafting boxes.
constexpr const char* kPanelPath = "assets/textures/gui/inventory.png";

inline uint32_t ui_pick_graphics_family(VkPhysicalDevice physical) {
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families.data());
    for (uint32_t i = 0; i < count; ++i) {
        if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0u) {
            return i;
        }
    }
    return UINT32_MAX;
}

// One image, one upload, one waited-on submit: the two UI images are built once.
inline bool ui_upload_image(Context& context, int32_t width, int32_t height, VkFormat format,
                  const std::vector<uint8_t>& pixels, VkImage& image, VmaAllocation& allocation,
                  VkImageView& view) {
    const VkDevice device = context.device();
    const uint32_t bytes_per_pixel = format == VK_FORMAT_R8_UNORM ? 1u : 4u;
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(width) * height * bytes_per_pixel;
    if (pixels.size() != static_cast<std::size_t>(bytes)) {
        std::fprintf(stderr, "ui: %zu bytes for a %dx%d image\n", pixels.size(), width, height);
        return false;
    }

    VkImageCreateInfo image_info{};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    image_info.format = format;
    image_info.extent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1};
    image_info.mipLevels = 1;
    image_info.arrayLayers = 1;
    image_info.samples = VK_SAMPLE_COUNT_1_BIT;
    image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo image_allocation{};
    image_allocation.usage = VMA_MEMORY_USAGE_AUTO;
    if (vmaCreateImage(context.allocator(), &image_info, &image_allocation, &image, &allocation,
                       nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vmaCreateImage failed\n");
        return false;
    }

    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = bytes;
    buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkBuffer staging = VK_NULL_HANDLE;
    VmaAllocation staging_allocation = VK_NULL_HANDLE;
    VmaAllocationCreateInfo staging_info{};
    staging_info.usage = VMA_MEMORY_USAGE_AUTO;
    staging_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    bool uploaded = false;
    if (vmaCreateBuffer(context.allocator(), &buffer_info, &staging_info, &staging,
                        &staging_allocation, nullptr) == VK_SUCCESS) {
        void* mapped = nullptr;
        if (vmaMapMemory(context.allocator(), staging_allocation, &mapped) == VK_SUCCESS) {
            std::memcpy(mapped, pixels.data(), static_cast<std::size_t>(bytes));
            vmaUnmapMemory(context.allocator(), staging_allocation);
            uploaded = true;
        }
    }
    if (uploaded) {
        uploaded = false;
        VkCommandPoolCreateInfo pool_create{};
        pool_create.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool_create.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool_create.queueFamilyIndex = ui_pick_graphics_family(context.physical_device());
        VkCommandPool pool = VK_NULL_HANDLE;
        if (vkCreateCommandPool(device, &pool_create, nullptr, &pool) == VK_SUCCESS) {
            VkCommandBufferAllocateInfo allocate{};
            allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            allocate.commandPool = pool;
            allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            allocate.commandBufferCount = 1;
            VkCommandBuffer cmd = VK_NULL_HANDLE;
            if (vkAllocateCommandBuffers(device, &allocate, &cmd) == VK_SUCCESS) {
                VkCommandBufferBeginInfo begin{};
                begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
                begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
                vkBeginCommandBuffer(cmd, &begin);
                VkImageMemoryBarrier to_transfer{};
                to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                to_transfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                to_transfer.image = image;
                to_transfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                     VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                                     &to_transfer);
                VkBufferImageCopy region{};
                region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                region.imageExtent = {static_cast<uint32_t>(width),
                                      static_cast<uint32_t>(height), 1};
                vkCmdCopyBufferToImage(cmd, staging, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                       1, &region);
                VkImageMemoryBarrier to_shader = to_transfer;
                to_shader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                to_shader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                to_shader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                to_shader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0,
                                     nullptr, 1, &to_shader);
                vkEndCommandBuffer(cmd);
                VkSubmitInfo submit{};
                submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
                submit.commandBufferCount = 1;
                submit.pCommandBuffers = &cmd;
                VkFenceCreateInfo fence_info{};
                fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
                VkFence fence = VK_NULL_HANDLE;
                vkCreateFence(device, &fence_info, nullptr, &fence);
                if (context.submit(submit, fence) == VK_SUCCESS) {
                    vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);
                    uploaded = true;
                }
                vkDestroyFence(device, fence, nullptr);
            }
            vkDestroyCommandPool(device, pool, nullptr);
        }
    }
    vmaDestroyBuffer(context.allocator(), staging, staging_allocation);
    if (!uploaded) {
        std::fprintf(stderr, "ui: the image could not be uploaded\n");
        return false;
    }

    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = format;
    view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(device, &view_info, nullptr, &view) != VK_SUCCESS) {
        std::fprintf(stderr, "ui: vkCreateImageView failed\n");
        return false;
    }
    return true;
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_UI_DEVICE_INTERNAL_HPP
