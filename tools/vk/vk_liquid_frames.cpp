// The world's liquid layers, stepped: a 16x16 frame copied into one subresource of the block
// array, so a pond's faces move without a rebuild. The rule, the play order and the reason are
// in the header beside this file; the array itself is `vk_texture.cpp`'s.

#include "tools/vk/vk_liquid_frames.hpp"

#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_pipeline.hpp"

#include "core/block_types.hpp"
#include "render/liquid_animation.hpp"
#include "render/liquid_texture.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// The array's layer size, which is the block art's own (`vk_texture.cpp`'s `kLayerSize`).
constexpr int32_t kLayerSize = 16;
// The game's tick, twenty a second: the animator holds a frame for a count of these.
constexpr double kTickSeconds = 0.05;
// One line a second at most. A step is once a hold time and it is not news.
constexpr double kPrintSeconds = 1.0;
// The layers this file animates, by the game's own liquid names. The block table resolves
// each one to the layer its faces sample.
constexpr int32_t kLiquidCount = 3;
const char* const kLiquidNames[kLiquidCount] = {"water", "lava", "acid"};

struct Layer {
    int32_t layer = -1;
    int32_t frames = 0;
    VoxelEngine::liquid::Strip strip;
    VoxelEngine::liquid::Animator animator;
};

struct State {
    VmaAllocator allocator = VK_NULL_HANDLE;
    VkImage image = VK_NULL_HANDLE;
    std::vector<Layer> layers;
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    uint8_t* mapped = nullptr;
    double accum = 0.0;
    double printed = -1.0;
    double worst_ms = 0.0;
    int64_t ticks = 0;
    int64_t copies = 0;
};

State g_state;

void reset() {
    g_state.layers.clear();
    g_state.image = VK_NULL_HANDLE;
    g_state.accum = 0.0;
    g_state.ticks = 0;
    g_state.copies = 0;
}

// The layer a liquid block's faces name, or -1. The six faces share one layer for the three
// liquids; the first face that has one answers.
int32_t layer_of_block(const char* name) {
    const VoxelEngine::BlockID id =
        VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name(name);
    if (id == 0) return -1;
    const VoxelEngine::BlockType& block =
        VoxelEngine::BlockRegistry::get_instance().get_block(id);
    for (int face = 0; face < 6; ++face) {
        if (block.texture_indices[face] > 0) return block.texture_indices[face];
    }
    return -1;
}

bool ensure_buffer(Context& context) {
    if (g_state.buffer != VK_NULL_HANDLE) return true;
    const VkDeviceSize bytes =
        static_cast<VkDeviceSize>(kLayerSize) * kLayerSize * 4u;
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = bytes;
    info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo alloc{};
    alloc.usage = VMA_MEMORY_USAGE_AUTO;
    alloc.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                  VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo info_out{};
    if (vmaCreateBuffer(context.allocator(), &info, &alloc, &g_state.buffer,
                        &g_state.allocation, &info_out) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: the liquid frame's staging buffer failed\n");
        g_state.buffer = VK_NULL_HANDLE;
        g_state.allocation = VK_NULL_HANDLE;
        return false;
    }
    g_state.mapped = static_cast<uint8_t*>(info_out.pMappedData);
    if (g_state.mapped == nullptr &&
        vmaMapMemory(context.allocator(), g_state.allocation,
                     reinterpret_cast<void**>(&g_state.mapped)) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: the liquid frame's staging buffer did not map\n");
        return false;
    }
    return true;
}

// One layer's new frame: write the bytes, then one command buffer that takes the layer out of
// the shader's layout, copies, and puts it back. The queue is waited on, because the frame's
// own draws read the array right after this and a fence per copy is the same wait by hand.
bool copy_frame(Context& context, const TextureArray& array, const Layer& layer) {
    if (!ensure_buffer(context)) return false;
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(kLayerSize) * kLayerSize * 4u;
    std::memcpy(g_state.mapped, layer.strip.frame_data(layer.animator.frame()),
                static_cast<size_t>(bytes));
    vmaFlushAllocation(context.allocator(), g_state.allocation, 0, bytes);

    VkCommandPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool_info.queueFamilyIndex = context.graphics_queue_family();
    VkCommandPool pool = VK_NULL_HANDLE;
    if (vkCreateCommandPool(context.device(), &pool_info, nullptr, &pool) != VK_SUCCESS) {
        return false;
    }
    VkCommandBufferAllocateInfo cmd_info{};
    cmd_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cmd_info.commandPool = pool;
    cmd_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cmd_info.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(context.device(), &cmd_info, &cmd) != VK_SUCCESS) {
        vkDestroyCommandPool(context.device(), pool, nullptr);
        return false;
    }
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(cmd, &begin) != VK_SUCCESS) {
        vkDestroyCommandPool(context.device(), pool, nullptr);
        return false;
    }

    const auto barrier = [&](VkImageLayout from, VkImageLayout to, VkAccessFlags src_access,
                             VkAccessFlags dst_access, VkPipelineStageFlags src_stage,
                             VkPipelineStageFlags dst_stage) {
        VkImageMemoryBarrier step{};
        step.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        step.oldLayout = from;
        step.newLayout = to;
        step.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        step.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        step.image = array.image();
        step.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                                 static_cast<uint32_t>(layer.layer), 1};
        step.srcAccessMask = src_access;
        step.dstAccessMask = dst_access;
        vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0, 0, nullptr, 0, nullptr, 1, &step);
    };
    barrier(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT);

    VkBufferImageCopy region{};
    region.bufferOffset = 0;
    region.bufferRowLength = 0;
    region.bufferImageHeight = 0;
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0,
                               static_cast<uint32_t>(layer.layer), 1};
    region.imageOffset = {0, 0, 0};
    region.imageExtent = {static_cast<uint32_t>(kLayerSize),
                          static_cast<uint32_t>(kLayerSize), 1};
    vkCmdCopyBufferToImage(cmd, g_state.buffer, array.image(),
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    barrier(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    if (vkEndCommandBuffer(cmd) != VK_SUCCESS) {
        vkDestroyCommandPool(context.device(), pool, nullptr);
        return false;
    }

    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    const bool ok = vkQueueSubmit(context.queue(), 1, &submit, VK_NULL_HANDLE) == VK_SUCCESS &&
                    vkQueueWaitIdle(context.queue()) == VK_SUCCESS;
    vkDestroyCommandPool(context.device(), pool, nullptr);
    return ok;
}

} // namespace

int32_t liquid_frames_begin(Context& context, const TextureArray& array) {
    const VkImage image = array.image();
    if (image == VK_NULL_HANDLE) return 0;
    if (g_state.image == image && !g_state.layers.empty()) {
        return static_cast<int32_t>(g_state.layers.size());
    }
    reset();
    g_state.allocator = context.allocator();
    g_state.image = image;
    // The strip is re-found on a new image, so the vector is sized once: an animator holds a
    // pointer to its own layer's strip, and a reallocation would leave it dangling.
    g_state.layers.reserve(kLiquidCount);
    int32_t found = 0;
    for (int32_t i = 0; i < kLiquidCount; ++i) {
        const char* const name = kLiquidNames[i];
        const int32_t layer = layer_of_block(name);
        if (layer <= 0) continue;
        VoxelEngine::liquid::Style style;
        if (!VoxelEngine::liquid::style_from_name(name, style)) continue;
        const VoxelEngine::liquid::Settings settings =
            VoxelEngine::liquid::style_settings(style, kLayerSize);
        Layer entry;
        entry.layer = layer;
        entry.strip = VoxelEngine::liquid::generate(settings);
        if (entry.strip.width != kLayerSize || entry.strip.frames <= 1) continue;
        entry.frames = entry.strip.frames;
        entry.animator.set_strip(&entry.strip);
        entry.animator.set_hold_ticks(settings.frame_time);
        std::printf("[v1] liquid: layer %d for '%s' steps %d frames (%d ticks a frame)\n",
                    entry.layer, name, entry.frames, entry.animator.hold_ticks());
        g_state.layers.push_back(std::move(entry));
        ++found;
    }
    if (found > 0) {
        std::printf("[v1] liquid: %d layer(s) step in place; %d bytes a copy\n", found,
                    static_cast<int>(kLayerSize * kLayerSize * 4));
    }
    return found;
}

int32_t liquid_frames_step(Context& context, const TextureArray& array) {
    if (g_state.layers.empty() || array.image() != g_state.image) return 0;
    const auto now = std::chrono::steady_clock::now();
    static auto last = now;
    double elapsed = std::chrono::duration<double>(now - last).count();
    last = now;
    // A pause in the debugger or a slow frame must not run the strip a second's worth of ticks
    // at once: the clock catches up over the next few frames instead.
    if (elapsed > 0.25) elapsed = 0.25;
    g_state.accum += elapsed;
    if (g_state.accum < kTickSeconds) return 0;
    int32_t stepped = 0;
    while (g_state.accum >= kTickSeconds) {
        g_state.accum -= kTickSeconds;
        ++g_state.ticks;
        for (Layer& layer : g_state.layers) {
            if (layer.animator.tick()) ++stepped;
        }
    }
    if (stepped == 0) return 0;
    const auto started = std::chrono::steady_clock::now();
    int32_t copied = 0;
    for (Layer& layer : g_state.layers) {
        if (!copy_frame(context, array, layer)) continue;
        ++copied;
        ++g_state.copies;
    }
    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
            .count();
    if (ms > g_state.worst_ms) g_state.worst_ms = ms;
    const double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();
    if (g_state.printed < 0.0 || seconds - g_state.printed >= kPrintSeconds) {
        g_state.printed = seconds;
        for (const Layer& layer : g_state.layers) {
            std::printf("[v1] liquid: layer %d frame %d of %d, %d copy, %.3f ms "
                        "(worst %.3f, %lld copies)\n",
                        layer.layer, layer.animator.frame(), layer.frames, copied, ms,
                        g_state.worst_ms, static_cast<long long>(g_state.copies));
        }
    }
    return copied;
}

void liquid_frames_destroy() {
    if (g_state.buffer != VK_NULL_HANDLE && g_state.allocator != VK_NULL_HANDLE) {
        vmaDestroyBuffer(g_state.allocator, g_state.buffer, g_state.allocation);
    }
    g_state.buffer = VK_NULL_HANDLE;
    g_state.allocation = VK_NULL_HANDLE;
    g_state.mapped = nullptr;
    g_state.allocator = VK_NULL_HANDLE;
    reset();
}

} // namespace detail
} // namespace vk1
