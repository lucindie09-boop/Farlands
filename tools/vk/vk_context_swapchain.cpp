#include "tools/vk/vk_context.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

// -----------------------------------------------------------------------------
// V1's context, part two: everything that is rebuilt when the window changes
// size — the swapchain images and views, the depth image, the render pass (which
// names the colour format, so it is rebuilt with it) and the framebuffers.
//
// `create()` calls these once in this order; `recreate_swapchain()` calls them
// again after tearing the old ones down. The render pass is part of the pair
// because its colour attachment format is the swapchain's.
// -----------------------------------------------------------------------------

namespace vk1 {

namespace {

// D32 is what a depth test needs and nothing more; the stencil variant is the
// fallback for a driver that will not give it.
bool has_depth_attachment(VkPhysicalDevice device, VkFormat format) {
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(device, format, &properties);
    return (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0;
}

} // namespace

bool Context::create_swapchain() {
    VkSurfaceCapabilitiesKHR caps{};
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device_, surface_, &caps) != VK_SUCCESS) {
        log_failure("vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
        return false;
    }

    uint32_t format_count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_, &format_count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(format_count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_, &format_count, formats.data());
    if (formats.empty()) {
        std::fprintf(stderr, "vulkan_v1: the surface offers no format\n");
        return false;
    }
    // sRGB if it is offered, because the light bytes are sRGB-ish shades and a
    // linear-only swapchain would make every surface look washed out; the first
    // format otherwise is what the surface says it can do.
    VkSurfaceFormatKHR chosen = formats.front();
    for (const VkSurfaceFormatKHR& format : formats) {
        if (format.format == VK_FORMAT_B8G8R8A8_SRGB
            && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen = format;
            break;
        }
    }
    color_format_ = chosen.format;

    // FIFO is the one present mode every surface must support, and it is the right
    // default: a FIFO frame time is the display's period, which is a measurement of
    // the monitor. `--novsync` asks for mailbox, the newest-frame-wins mode; when
    // the surface does not list it, immediate is the next best, and fifo is what is
    // left. `present_mode_` records what was actually created, so the driver prints
    // the truth rather than the request.
    present_mode_ = VK_PRESENT_MODE_FIFO_KHR;
    if (preferred_present_mode_ != VK_PRESENT_MODE_FIFO_KHR) {
        uint32_t mode_count = 0;
        vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_, &mode_count, nullptr);
        std::vector<VkPresentModeKHR> modes(mode_count);
        if (mode_count > 0) {
            vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_, &mode_count,
                                                      modes.data());
            for (const VkPresentModeKHR mode : modes) {
                if (mode == preferred_present_mode_) {
                    present_mode_ = mode;
                    break;
                }
            }
            if (present_mode_ == VK_PRESENT_MODE_FIFO_KHR) {
                for (const VkPresentModeKHR mode : modes) {
                    if (mode == VK_PRESENT_MODE_IMMEDIATE_KHR) {
                        present_mode_ = mode;
                        break;
                    }
                }
            }
        }
    }
    const VkPresentModeKHR present_mode = present_mode_;

    if (caps.currentExtent.width != 0xFFFFFFFFu) {
        extent_ = caps.currentExtent;
    } else {
        extent_.width = std::clamp(pending_width_ != 0 ? pending_width_ : 1280u,
                                   caps.minImageExtent.width, caps.maxImageExtent.width);
        extent_.height = std::clamp(pending_height_ != 0 ? pending_height_ : 720u,
                                    caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (extent_.width == 0 || extent_.height == 0) {
        std::fprintf(stderr, "vulkan_v1: the window has no drawable area\n");
        return false;
    }

    uint32_t image_count = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && image_count > caps.maxImageCount) {
        image_count = caps.maxImageCount;
    }

    // Opaque is what every surface offers; the loop is what a driver that does
    // not needs, and it costs four lines.
    VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if ((caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) == 0) {
        for (uint32_t bit = 0; bit < 5; ++bit) {
            if ((caps.supportedCompositeAlpha & (1u << bit)) != 0) {
                alpha = static_cast<VkCompositeAlphaFlagBitsKHR>(1u << bit);
                break;
            }
        }
    }

    VkSwapchainCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = surface_;
    info.minImageCount = image_count;
    info.imageFormat = chosen.format;
    info.imageColorSpace = chosen.colorSpace;
    info.imageExtent = extent_;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = alpha;
    info.presentMode = present_mode;
    info.clipped = VK_TRUE;

    const uint32_t indices[] = {graphics_family_, present_family_};
    if (graphics_family_ != present_family_) {
        info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        info.queueFamilyIndexCount = 2;
        info.pQueueFamilyIndices = indices;
    } else {
        info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }

    if (vkCreateSwapchainKHR(device_, &info, nullptr, &swapchain_) != VK_SUCCESS) {
        log_failure("vkCreateSwapchainKHR");
        return false;
    }
    vkGetSwapchainImagesKHR(device_, swapchain_, &image_count, nullptr);
    images_.resize(image_count);
    vkGetSwapchainImagesKHR(device_, swapchain_, &image_count, images_.data());

    image_views_.resize(images_.size(), VK_NULL_HANDLE);
    for (size_t i = 0; i < images_.size(); ++i) {
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = images_[i];
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = color_format_;
        view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view.subresourceRange.levelCount = 1;
        view.subresourceRange.layerCount = 1;
        if (vkCreateImageView(device_, &view, nullptr, &image_views_[i]) != VK_SUCCESS) {
            log_failure("vkCreateImageView (swapchain)");
            return false;
        }
    }
    return true;
}

bool Context::create_depth_resources() {
    depth_format_ = has_depth_attachment(physical_device_, VK_FORMAT_D32_SFLOAT)
                      ? VK_FORMAT_D32_SFLOAT
                      : VK_FORMAT_D32_SFLOAT_S8_UINT;

    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = depth_format_;
    image.extent = {extent_.width, extent_.height, 1};
    image.mipLevels = 1;
    image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(device_, &image, nullptr, &depth_image_) != VK_SUCCESS) {
        log_failure("vkCreateImage (depth)");
        return false;
    }

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, depth_image_, &requirements);
    const uint32_t type = find_memory_type(requirements.memoryTypeBits,
                                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type == ~0u) {
        std::fprintf(stderr, "vulkan_v1: no device-local memory for the depth image\n");
        return false;
    }
    VkMemoryAllocateInfo allocation{};
    allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = type;
    if (vkAllocateMemory(device_, &allocation, nullptr, &depth_memory_) != VK_SUCCESS) {
        log_failure("vkAllocateMemory (depth)");
        return false;
    }
    if (vkBindImageMemory(device_, depth_image_, depth_memory_, 0) != VK_SUCCESS) {
        log_failure("vkBindImageMemory (depth)");
        return false;
    }

    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = depth_image_;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = depth_format_;
    view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    view.subresourceRange.levelCount = 1;
    view.subresourceRange.layerCount = 1;
    if (vkCreateImageView(device_, &view, nullptr, &depth_view_) != VK_SUCCESS) {
        log_failure("vkCreateImageView (depth)");
        return false;
    }
    return true;
}

bool Context::create_render_pass() {
    VkAttachmentDescription attachments[2]{};
    // Colour: cleared to the sky each frame, then handed to the swapchain.
    attachments[0].format = color_format_;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    // Depth: never read outside the pass, so the contents are not worth keeping.
    attachments[1].format = depth_format_;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference color_reference{};
    color_reference.attachment = 0;
    color_reference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAttachmentReference depth_reference{};
    depth_reference.attachment = 1;
    depth_reference.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color_reference;
    subpass.pDepthStencilAttachment = &depth_reference;

    // The pass writes the image it is about to be handed, so the transition has
    // to wait for the image to be available and for the previous pass's writes.
    VkSubpassDependency dependencies[2]{};
    dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[0].dstSubpass = 0;
    dependencies[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
                                 | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependencies[0].dstStageMask = dependencies[0].srcStageMask;
    dependencies[0].srcAccessMask = 0;
    dependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
                                  | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dependencies[1].srcSubpass = 0;
    dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[1].srcStageMask = dependencies[0].srcStageMask;
    dependencies[1].dstStageMask = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
    dependencies[1].srcAccessMask = dependencies[0].dstAccessMask;
    dependencies[1].dstAccessMask = 0;

    VkRenderPassCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    info.attachmentCount = 2;
    info.pAttachments = attachments;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    info.dependencyCount = 2;
    info.pDependencies = dependencies;
    if (vkCreateRenderPass(device_, &info, nullptr, &render_pass_) != VK_SUCCESS) {
        log_failure("vkCreateRenderPass");
        return false;
    }
    return true;
}

bool Context::create_framebuffers() {
    framebuffers_.resize(image_views_.size(), VK_NULL_HANDLE);
    for (size_t i = 0; i < image_views_.size(); ++i) {
        const VkImageView views[] = {image_views_[i], depth_view_};
        VkFramebufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        info.renderPass = render_pass_;
        info.attachmentCount = 2;
        info.pAttachments = views;
        info.width = extent_.width;
        info.height = extent_.height;
        info.layers = 1;
        if (vkCreateFramebuffer(device_, &info, nullptr, &framebuffers_[i]) != VK_SUCCESS) {
            log_failure("vkCreateFramebuffer");
            return false;
        }
    }
    return true;
}

void Context::destroy_swapchain_views() {
    for (VkFramebuffer framebuffer : framebuffers_) {
        if (framebuffer != VK_NULL_HANDLE) {
            vkDestroyFramebuffer(device_, framebuffer, nullptr);
        }
    }
    framebuffers_.clear();
    if (depth_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device_, depth_view_, nullptr);
        depth_view_ = VK_NULL_HANDLE;
    }
    if (depth_image_ != VK_NULL_HANDLE) {
        vkDestroyImage(device_, depth_image_, nullptr);
        depth_image_ = VK_NULL_HANDLE;
    }
    if (depth_memory_ != VK_NULL_HANDLE) {
        vkFreeMemory(device_, depth_memory_, nullptr);
        depth_memory_ = VK_NULL_HANDLE;
    }
    for (VkImageView view : image_views_) {
        if (view != VK_NULL_HANDLE) {
            vkDestroyImageView(device_, view, nullptr);
        }
    }
    image_views_.clear();
    images_.clear();
    if (swapchain_ != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(device_, swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }
}

bool Context::recreate_swapchain() {
    if (device_ == VK_NULL_HANDLE) {
        return false;
    }
    vkDeviceWaitIdle(device_);
    destroy_swapchain_views();
    // The pass names the colour format, so a new swapchain can need a new pass:
    // both go and both come back.
    if (render_pass_ != VK_NULL_HANDLE) {
        vkDestroyRenderPass(device_, render_pass_, nullptr);
    }
    render_pass_ = VK_NULL_HANDLE;
    if (!create_swapchain() || !create_render_pass() || !create_depth_resources()
        || !create_framebuffers()) {
        return false;
    }
    rebuild_wanted_ = false;
    return true;
}

void Context::resize(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) {
        return;  // minimised: keep drawing the old size until it comes back
    }
    if (width == pending_width_ && height == pending_height_) {
        return;
    }
    pending_width_ = width;
    pending_height_ = height;
    rebuild_wanted_ = true;
}

} // namespace vk1
