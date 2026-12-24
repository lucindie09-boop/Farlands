// The block array's format: the mip chain, the BC1 storage, and the one upload that places
// either into the array image. See vk_texture_mips.hpp for what the two settings rows mean.
//
// Everything here is load-time work, plus the liquid strip's per-hold-time layer write: a submit
// that is waited on is fine at that cadence and is what keeps the image's layout simple to read
// (it is always SHADER_READ_ONLY_OPTIMAL between calls).

#include "src/client/render/vk_texture_mips.hpp"

#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_texture_mips_internal.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace vk1 {

namespace {

// The bytes one layer of `size` takes in this format: 4 bytes a texel, or 8 a 4x4 block.
VkDeviceSize layer_bytes(uint32_t size, bool compressed) {
    if (!compressed) {
        return static_cast<VkDeviceSize>(size) * size * 4u;
    }
    const uint32_t blocks = size / 4u;
    return static_cast<VkDeviceSize>(blocks) * blocks * 8u;
}

} // namespace

namespace texture_mips {

uint32_t level_count(uint32_t size, bool compressed) {
    uint32_t levels = 1;
    uint32_t current = size;
    while (current > 1) {
        // A block-compressed image may not go below its block size, so a BC1 chain stops at
        // 4x4 and the sampler's last level is the smallest one the format can hold.
        if (compressed && current <= 4) break;
        current >>= 1;
        ++levels;
    }
    return levels;
}

void downsample(const uint8_t* src, uint32_t size, uint8_t* dst, uint32_t half) {
    for (uint32_t y = 0; y < half; ++y) {
        for (uint32_t x = 0; x < half; ++x) {
            const std::size_t top_left =
                (static_cast<std::size_t>(y) * 2u * size
                 + static_cast<std::size_t>(x) * 2u) * 4u;
            const std::size_t bottom_left = top_left + static_cast<std::size_t>(size) * 4u;
            uint8_t* out = dst + (static_cast<std::size_t>(y) * half + x) * 4u;
            for (int c = 0; c < 4; ++c) {
                const uint32_t sum = static_cast<uint32_t>(src[top_left + c]) +
                                     src[top_left + 4 + c] + src[bottom_left + c] +
                                     src[bottom_left + 4 + c];
                // Rounded, not truncated: a flat colour must stay that exact colour at every
                // level, or a wall fades as it recedes.
                out[c] = static_cast<uint8_t>((sum + 2u) / 4u);
            }
        }
    }
}

bool layer_level_bytes(const uint8_t* rgba, const ArrayFormat& format, uint32_t level,
                       std::vector<uint8_t>& out) {
    if (rgba == nullptr) return false;
    if (level >= format.levels()) return false;
    // The chain is built from the level above it, not from level 0, so a texel is the average
    // of the 2x2 that contains it and never a sample of a larger footprint.
    uint32_t size = format.size;
    std::vector<uint8_t> current(rgba, rgba + static_cast<std::size_t>(size) * size * 4u);
    std::vector<uint8_t> next;
    for (uint32_t at = 0; at < level; ++at) {
        const uint32_t half = std::max(1u, size / 2u);
        next.assign(static_cast<std::size_t>(half) * half * 4u, 0);
        downsample(current.data(), size, next.data(), half);
        current.swap(next);
        size = half;
    }
    if (!format.compressed) {
        out = std::move(current);
        return true;
    }
    return encode_bc1(current.data(), std::max(1u, size), out);
}

bool build_array_levels(const std::vector<uint8_t>& rgba_layers, const ArrayFormat& format,
                        std::vector<uint8_t>& bytes, std::vector<VkBufferImageCopy>& regions) {
    const std::size_t level0_layer = static_cast<std::size_t>(format.size) * format.size * 4u;
    if (rgba_layers.size() != level0_layer * format.count) {
        std::fprintf(stderr, "texture array: %zu bytes for %u layers of %u px\n",
                     rgba_layers.size(), format.count, format.size);
        return false;
    }
    const uint32_t levels = format.levels();
    bytes.clear();
    regions.clear();

    // Level-major, layer-major within a level: the shape a single buffer copy per level needs.
    // The uncompressed levels are kept beside the encoded ones because the next level is built
    // from them, and an encoded level cannot be downsampled.
    std::vector<std::vector<uint8_t>> plain(levels);
    plain[0] = rgba_layers;
    for (uint32_t level = 1; level < levels; ++level) {
        const uint32_t from_size = std::max(1u, format.size >> (level - 1));
        const uint32_t to_size = std::max(1u, format.size >> level);
        const std::size_t from_layer = static_cast<std::size_t>(from_size) * from_size * 4u;
        const std::size_t to_layer = static_cast<std::size_t>(to_size) * to_size * 4u;
        plain[level].assign(to_layer * format.count, 0);
        for (uint32_t layer = 0; layer < format.count; ++layer) {
            downsample(plain[level - 1].data() + layer * from_layer, from_size,
                       plain[level].data() + layer * to_layer, to_size);
        }
    }

    std::vector<uint8_t> encoded;
    for (uint32_t level = 0; level < levels; ++level) {
        const uint32_t level_size = std::max(1u, format.size >> level);
        const std::size_t source_layer = static_cast<std::size_t>(level_size) * level_size * 4u;
        const VkDeviceSize offset = static_cast<VkDeviceSize>(bytes.size());
        for (uint32_t layer = 0; layer < format.count; ++layer) {
            const uint8_t* source = plain[level].data() + layer * source_layer;
            if (format.compressed) {
                if (!encode_bc1(source, level_size, encoded)) return false;
                bytes.insert(bytes.end(), encoded.begin(), encoded.end());
            } else {
                bytes.insert(bytes.end(), source, source + source_layer);
            }
        }
        VkBufferImageCopy region{};
        region.bufferOffset = offset;
        region.bufferRowLength = 0;
        region.bufferImageHeight = 0;
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, format.count};
        region.imageOffset = {0, 0, 0};
        region.imageExtent = {level_size, level_size, 1};
        regions.push_back(region);
    }
    return true;
}

bool upload_array_copies(Context& context, VkImage image, uint32_t first_layer,
                         uint32_t layer_count, uint32_t level_count,
                         const std::vector<uint8_t>& bytes,
                         const std::vector<VkBufferImageCopy>& regions, bool from_undefined) {
    const VkDevice device = context.device();
    if (bytes.empty() || regions.empty()) return false;

    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = static_cast<VkDeviceSize>(bytes.size());
    buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkBuffer staging = VK_NULL_HANDLE;
    VmaAllocation staging_allocation = VK_NULL_HANDLE;
    VmaAllocationCreateInfo staging_info{};
    staging_info.usage = VMA_MEMORY_USAGE_AUTO;
    staging_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    if (vmaCreateBuffer(context.allocator(), &buffer_info, &staging_info, &staging,
                        &staging_allocation, nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vmaCreateBuffer (staging) failed\n");
        return false;
    }
    void* mapped = nullptr;
    if (vmaMapMemory(context.allocator(), staging_allocation, &mapped) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: the staging buffer could not be mapped\n");
        vmaDestroyBuffer(context.allocator(), staging, staging_allocation);
        return false;
    }
    std::memcpy(mapped, bytes.data(), bytes.size());
    vmaUnmapMemory(context.allocator(), staging_allocation);

    VkCommandPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool_info.queueFamilyIndex = context.graphics_queue_family();
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    bool ok = vkCreateCommandPool(device, &pool_info, nullptr, &pool) == VK_SUCCESS;
    if (ok) {
        VkCommandBufferAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocate.commandPool = pool;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 1;
        ok = vkAllocateCommandBuffers(device, &allocate, &cmd) == VK_SUCCESS;
    }
    if (ok) {
        VkCommandBufferBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        ok = vkBeginCommandBuffer(cmd, &begin) == VK_SUCCESS;
    }

    if (ok) {
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, level_count,
                                            first_layer, layer_count};
        // Between calls the image is in the shader's read layout; a brand-new image is in the
        // undefined one, and its contents are about to be thrown away anyway.
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange = range;
        barrier.oldLayout = from_undefined ? VK_IMAGE_LAYOUT_UNDEFINED
                                           : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.srcAccessMask = from_undefined ? 0 : VK_ACCESS_SHADER_READ_BIT;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd, from_undefined ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT
                                                 : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &barrier);

        vkCmdCopyBufferToImage(cmd, staging, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               static_cast<uint32_t>(regions.size()), regions.data());

        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &barrier);
        ok = vkEndCommandBuffer(cmd) == VK_SUCCESS;
    }

    if (ok) {
        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        VkFenceCreateInfo fence_info{};
        fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        VkFence fence = VK_NULL_HANDLE;
        if (vkCreateFence(device, &fence_info, nullptr, &fence) == VK_SUCCESS) {
            ok = context.submit(submit, fence) == VK_SUCCESS;
            if (ok) ok = vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX) == VK_SUCCESS;
            vkDestroyFence(device, fence, nullptr);
        } else {
            ok = false;
        }
    }
    if (pool != VK_NULL_HANDLE) vkDestroyCommandPool(device, pool, nullptr);
    vmaDestroyBuffer(context.allocator(), staging, staging_allocation);
    if (!ok) std::fprintf(stderr, "texture array: the upload failed\n");
    return ok;
}

bool format_is_samplable(Context& context, VkFormat format) {
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(context.physical_device(), format, &properties);
    return (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0;
}

} // namespace texture_mips

uint32_t ArrayFormat::levels() const noexcept {
    if (!mipmaps) return 1;
    return texture_mips::level_count(size, compressed);
}

VkFormat ArrayFormat::format() const noexcept {
    return compressed ? VK_FORMAT_BC1_RGBA_SRGB_BLOCK : VK_FORMAT_R8G8B8A8_SRGB;
}

VkDeviceSize ArrayFormat::level_bytes(uint32_t level) const noexcept {
    const uint32_t level_size = std::max(1u, size >> level);
    return layer_bytes(level_size, compressed) * count;
}

bool create_array_image(Context& context, ArrayFormat& format,
                        const std::vector<uint8_t>& rgba_layers, VkImage& image,
                        VmaAllocation& allocation, VkImageView& view) {
    // A device that cannot sample BC1 must not be handed a BC1 image: the row would black the
    // world out, and the honest answer is to keep the uncompressed array and say so.
    if (format.compressed && !texture_mips::format_is_samplable(context, format.format())) {
        std::printf("[v1] compression: this device cannot sample BC1, the array stays RGBA8\n");
        format.compressed = false;
    }

    std::vector<uint8_t> bytes;
    std::vector<VkBufferImageCopy> regions;
    if (!texture_mips::build_array_levels(rgba_layers, format, bytes, regions)) {
        return false;
    }

    VkImageCreateInfo image_info{};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    // sRGB, so a sample is decoded to linear before it is filtered or lit: the game's
    // `source_color`. Without it the scene target encodes the art a second time.
    image_info.format = format.format();
    image_info.extent = {format.size, format.size, 1};
    image_info.mipLevels = format.levels();
    image_info.arrayLayers = format.count;
    image_info.samples = VK_SAMPLE_COUNT_1_BIT;
    image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    // One image, one VMA suballocation: an array is a quarter of a megabyte and lives for the
    // whole run, so it is exactly what a pool is for.
    VmaAllocationCreateInfo image_allocation{};
    image_allocation.usage = VMA_MEMORY_USAGE_AUTO;
    if (vmaCreateImage(context.allocator(), &image_info, &image_allocation, &image, &allocation,
                       nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vmaCreateImage failed\n");
        return false;
    }

    // The image just came out of VMA in the undefined layout and nothing has read it, so the
    // upload takes the transition itself.
    if (!texture_mips::upload_array_copies(context, image, 0, format.count, format.levels(),
                                           bytes, regions, /*from_undefined=*/true)) {
        return false;
    }

    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    view_info.format = format.format();
    view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, format.levels(), 0, format.count};
    if (vkCreateImageView(context.device(), &view_info, nullptr, &view) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkCreateImageView failed\n");
        return false;
    }
    return true;
}

} // namespace vk1
