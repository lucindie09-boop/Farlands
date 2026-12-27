#ifndef FARLANDS_VK_POST_INTERNAL_HPP
#define FARLANDS_VK_POST_INTERNAL_HPP

// -----------------------------------------------------------------------------
// What vk_post_setup.cpp and vk_post_history.cpp share: the one-image target
// maker, lifted out of the setup file's anonymous namespace when the history
// targets moved to their own file. It was `make_target` there; the `post_`
// prefix keeps it distinct in `vk1::detail`, which a header's names enter.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

// One image the chain can write and then sample. The pass clears it, so its contents are
// never loaded and only its layout matters.
inline bool post_make_target(Context& context, VkFormat format, VkExtent2D extent,
                             VkImageUsageFlags usage, VkImage& image,
                             VmaAllocation& allocation, VkImageView& view) {
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {extent.width, extent.height, 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    if (vmaCreateImage(context.allocator(), &info, &allocation_info, &image, &allocation,
                       nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "post: vmaCreateImage failed\n");
        return false;
    }
    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = format;
    view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(context.device(), &view_info, nullptr, &view) != VK_SUCCESS) {
        std::fprintf(stderr, "post: vkCreateImageView failed\n");
        return false;
    }
    return true;
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_POST_INTERNAL_HPP
