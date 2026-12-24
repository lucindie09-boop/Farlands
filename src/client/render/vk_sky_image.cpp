// The sky's image upload: the same steps the UI pass's `upload_image` takes -- create, stage,
// copy, transition, view -- cut down to the one format the atmosphere files are in.
//
// See `vk_sky_image.hpp` for why this is a file of its own.

#include "src/client/render/vk_sky_image.hpp"

#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_texture_sources.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

uint32_t pick_graphics_family(VkPhysicalDevice physical) {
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

bool upload_pixels(Context& context, int32_t width, int32_t height,
                   const std::vector<uint8_t>& pixels, VkImage& image, VmaAllocation& allocation,
                   VkImageView& view) {
    const VkDevice device = context.device();
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(width) * height * 4;
    if (pixels.size() != static_cast<std::size_t>(bytes)) {
        std::fprintf(stderr, "sky: %zu bytes for a %dx%d image\n", pixels.size(), width, height);
        return false;
    }

    VkImageCreateInfo image_info{};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    image_info.format = VK_FORMAT_R8G8B8A8_UNORM;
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
        std::fprintf(stderr, "sky: vmaCreateImage failed\n");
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
        pool_create.queueFamilyIndex = pick_graphics_family(context.physical_device());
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
        std::fprintf(stderr, "sky: the image could not be uploaded\n");
        return false;
    }

    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = VK_FORMAT_R8G8B8A8_UNORM;
    view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(device, &view_info, nullptr, &view) != VK_SUCCESS) {
        std::fprintf(stderr, "sky: vkCreateImageView failed\n");
        return false;
    }
    return true;
}

} // namespace

bool upload_sky_image(Context& context, const char* path, VkImage& image,
                      VmaAllocation& allocation, VkImageView& view) {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;
    if (!decode_image_rgba8(path != nullptr ? path : "", width, height, pixels)) {
        std::fprintf(stderr, "sky: %s did not decode; the sky samples a white texel there\n",
                     path != nullptr ? path : "(null)");
        width = 1;
        height = 1;
        pixels.assign(4, 255);
    }
    return upload_pixels(context, width, height, pixels, image, allocation, view);
}

} // namespace detail
} // namespace vk1
