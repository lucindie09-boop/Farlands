#include "src/client/render/vk_context_targets.hpp"

#include "src/client/render/vk_context.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

// -----------------------------------------------------------------------------
// ContextTargets, part one: everything that is rebuilt when the window changes
// size — the swapchain images and views, the depth image, the present render
// pass (which names the colour format, so it is rebuilt with it) and the
// framebuffers.
//
// `create()` calls these once in this order; `recreate()` calls them again
// after tearing the old ones down. The scene half is vk_context_scene.cpp.
//
// The device, allocator, surface and queue families come through `owner_` --
// the Context this was constructed with -- because they are ContextDevice's,
// not this class's.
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

bool ContextTargets::create_swapchain() {
    const VkDevice device = owner_->device_.device();
    const VkPhysicalDevice physical = owner_->device_.physical_device();
    const VkSurfaceKHR surface = owner_->device_.surface();

    VkSurfaceCapabilitiesKHR caps{};
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &caps) != VK_SUCCESS) {
        context_detail::log_failure("vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
        return false;
    }

    uint32_t format_count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &format_count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(format_count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &format_count, formats.data());
    if (formats.empty()) {
        std::fprintf(stderr, "vulkan_v1: the surface offers no format\n");
        return false;
    }
    // UNORM: the 2D layer and the post passes work on sRGB bytes, as the game's canvas
    // does. Only the 3D pass encodes, through its own sRGB view (vk_context_scene.cpp).
    VkSurfaceFormatKHR chosen = formats.front();
    for (const VkSurfaceFormatKHR& format : formats) {
        if (format.format == VK_FORMAT_B8G8R8A8_UNORM
            && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen = format;
            break;
        }
    }
    color_format_ = chosen.format;

    // FIFO is the one present mode every surface must support, and it is the right
    // default: a FIFO frame time is the display's period, which is a measurement of
    // the monitor. Vsync off (the default, the game's own `vsync_mode=0`) asks for
    // mailbox, the newest-frame-wins mode; `--vsync` leaves this at fifo. When
    // the surface does not list it, immediate is the next best, and fifo is what is
    // left. `present_mode_` records what was actually created, so the driver prints
    // the truth rather than the request.
    present_mode_ = VK_PRESENT_MODE_FIFO_KHR;
    if (preferred_present_mode_ != VK_PRESENT_MODE_FIFO_KHR) {
        uint32_t mode_count = 0;
        vkGetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &mode_count, nullptr);
        std::vector<VkPresentModeKHR> modes(mode_count);
        if (mode_count > 0) {
            vkGetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &mode_count,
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
        // The window's own default (main.cpp) is the fallback, so a surface that does
        // not report a current extent still gets the size the baseline was taken at.
        extent_.width = std::clamp(pending_width_ != 0 ? pending_width_ : 1152u,
                                   caps.minImageExtent.width, caps.maxImageExtent.width);
        extent_.height = std::clamp(pending_height_ != 0 ? pending_height_ : 648u,
                                    caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (extent_.width == 0 || extent_.height == 0) {
        std::fprintf(stderr, "vulkan_v1: the window has no drawable area\n");
        return false;
    }

    // One more than the classic +1: a present holds its image until the
    // compositor releases it, and at uncapped frame rates the acquire starves
    // whenever every image is checked out at once -- the 250 ms timeouts seen
    // while the presenter thread queued behind streaming workers. The extra
    // image is cheap slack in mailbox mode.
    uint32_t image_count = caps.minImageCount + 2;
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
    info.surface = surface;
    info.minImageCount = image_count;
    info.imageFormat = chosen.format;
    info.imageColorSpace = chosen.colorSpace;
    info.imageExtent = extent_;
    info.imageArrayLayers = 1;
    // `--shot` copies the presented image to a buffer after the render pass.
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = alpha;
    info.presentMode = present_mode;
    info.clipped = VK_TRUE;

    const uint32_t graphics = owner_->device_.graphics_family();
    const uint32_t present = owner_->device_.present_family();
    const uint32_t indices[] = {graphics, present};
    if (graphics != present) {
        info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        info.queueFamilyIndexCount = 2;
        info.pQueueFamilyIndices = indices;
    } else {
        info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }

    if (vkCreateSwapchainKHR(device, &info, nullptr, &swapchain_) != VK_SUCCESS) {
        context_detail::log_failure("vkCreateSwapchainKHR");
        return false;
    }
    vkGetSwapchainImagesKHR(device, swapchain_, &image_count, nullptr);
    images_.resize(image_count);
    vkGetSwapchainImagesKHR(device, swapchain_, &image_count, images_.data());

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
        if (vkCreateImageView(device, &view, nullptr, &image_views_[i]) != VK_SUCCESS) {
            context_detail::log_failure("vkCreateImageView (swapchain)");
            return false;
        }
    }
    // One present semaphore a swapchain image, made here because their number is the image count.
    // A single one for the run is the spec hazard: the present engine can still be waiting on the
    // semaphore of an image whose frame fence has already signalled, and the next frame would
    // signal it again while that wait is pending. `vkAcquireNextImageKHR` hands back only an image
    // the engine has released, so indexing by image gives each present its own.
    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    render_finished_.clear();
    render_finished_.resize(images_.size(), VK_NULL_HANDLE);
    for (size_t i = 0; i < images_.size(); ++i) {
        if (vkCreateSemaphore(device, &semaphore, nullptr, &render_finished_[i]) != VK_SUCCESS) {
            context_detail::log_failure("vkCreateSemaphore (present)");
            return false;
        }
    }
    return true;
}

bool ContextTargets::create_depth_resources() {
    const VkDevice device = owner_->device_.device();
    const VkPhysicalDevice physical = owner_->device_.physical_device();
    depth_format_ = has_depth_attachment(physical, VK_FORMAT_D32_SFLOAT)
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
    // Created through VMA so the depth image is a suballocation like everything else:
    // this runs on every resize, and a device memory object per resize is the same
    // 4096-allocation ceiling the surfaces had.
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    if (vmaCreateImage(owner_->device_.allocator(), &image, &allocation_info, &depth_image_,
                       &depth_allocation_, nullptr) != VK_SUCCESS) {
        context_detail::log_failure("vmaCreateImage (depth)");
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
    if (vkCreateImageView(device, &view, nullptr, &depth_view_) != VK_SUCCESS) {
        context_detail::log_failure("vkCreateImageView (depth)");
        return false;
    }
    return true;
}

bool ContextTargets::create_render_pass() {
    const VkDevice device = owner_->device_.device();
    // What this pass was built for, so `recreate` can tell a rebuild from a resize.
    present_pass_color_ = color_format_;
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
    if (vkCreateRenderPass(device, &info, nullptr, &render_pass_) != VK_SUCCESS) {
        context_detail::log_failure("vkCreateRenderPass");
        return false;
    }
    return true;
}

bool ContextTargets::create_framebuffers() {
    const VkDevice device = owner_->device_.device();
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
        if (vkCreateFramebuffer(device, &info, nullptr, &framebuffers_[i]) != VK_SUCCESS) {
            context_detail::log_failure("vkCreateFramebuffer");
            return false;
        }
    }
    return true;
}

void ContextTargets::destroy_swapchain_views() {
    const VkDevice device = owner_->device_.device();
    for (VkFramebuffer framebuffer : framebuffers_) {
        if (framebuffer != VK_NULL_HANDLE) {
            vkDestroyFramebuffer(device, framebuffer, nullptr);
        }
    }
    framebuffers_.clear();
    if (depth_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, depth_view_, nullptr);
        depth_view_ = VK_NULL_HANDLE;
    }
    if (depth_image_ != VK_NULL_HANDLE) {
        // Destroys the image and frees its suballocation in one call; a separate
        // vkDestroyImage here would be a double destroy.
        vmaDestroyImage(owner_->device_.allocator(), depth_image_, depth_allocation_);
        depth_image_ = VK_NULL_HANDLE;
        depth_allocation_ = VK_NULL_HANDLE;
    }
    for (VkImageView view : image_views_) {
        if (view != VK_NULL_HANDLE) {
            vkDestroyImageView(device, view, nullptr);
        }
    }
    image_views_.clear();
    images_.clear();
    // The present semaphores go with the images they belong to. Safe here because both callers
    // (`recreate` and `Context::destroy`) wait for the device first, so no present is
    // still waiting on one of them.
    for (VkSemaphore semaphore : render_finished_) {
        if (semaphore != VK_NULL_HANDLE) {
            vkDestroySemaphore(device, semaphore, nullptr);
        }
    }
    render_finished_.clear();
    if (capture_buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(owner_->device_.allocator(), capture_buffer_, capture_allocation_);
        capture_buffer_ = VK_NULL_HANDLE;
        capture_allocation_ = VK_NULL_HANDLE;
    }
    capture_mapped_ = nullptr;
    capture_extent_ = {0, 0};
    capture_ready_ = false;
    if (swapchain_ != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(device, swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }
}

bool ContextTargets::recreate() {
    const VkDevice device = owner_->device_.device();
    if (device == VK_NULL_HANDLE) {
        return false;
    }
    // `begin_frame` already waited the frame fence before asking for a rebuild. Draining the
    // present queue covers the present request and its wait on the image's semaphore without
    // idling the graphics or upload queues, which hold nothing of the swapchain's.
    owner_->wait_frame();
    // The presenter may still hold queued presents for the swapchain about to die: flush
    // makes every one of them an executed call, then the call mutex keeps a new one from
    // starting until the rebuild is done.
    owner_->presenter_.flush();
    std::lock_guard<std::mutex> call(owner_->presenter_.call_mutex);
    const VkQueue present_queue = owner_->device_.present_queue();
    if (present_queue != VK_NULL_HANDLE) {
        vkQueueWaitIdle(present_queue);
    }
    destroy_swapchain_views();
    if (!create_swapchain()) {
        return false;
    }
    // Depth before the pass: the pass's depth attachment names the format that
    // `create_depth_resources` picks from the device, and a pass built first had
    // VK_FORMAT_UNDEFINED there (the validation layer named it).
    if (!create_depth_resources()) {
        return false;
    }
    // The PRESENT pass names the colour format and nothing about the size, so a resize keeps
    // it and the chain's composite pipelines stay valid. Only a surface that hands back a
    // different format -- a window moved to another display, on a driver that does that --
    // needs it rebuilt, and the scene pass follows the same rule. The framebuffers come after
    // this, because they name the pass.
    if (render_pass_ == VK_NULL_HANDLE || present_pass_color_ != color_format_) {
        if (render_pass_ != VK_NULL_HANDLE) {
            vkDestroyRenderPass(device, render_pass_, nullptr);
            render_pass_ = VK_NULL_HANDLE;
        }
        if (!create_render_pass()) {
            return false;
        }
    }
    if (!create_framebuffers() || !create_scene_resources()) {
        return false;
    }
    rebuild_wanted_ = false;
    return true;
}

void ContextTargets::resize(uint32_t width, uint32_t height) {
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

void ContextTargets::destroy() {
    const VkDevice device = owner_->device_.device();
    destroy_swapchain_views();
    destroy_scene_resources();
    if (device != VK_NULL_HANDLE && render_pass_ != VK_NULL_HANDLE) {
        vkDestroyRenderPass(device, render_pass_, nullptr);
        render_pass_ = VK_NULL_HANDLE;
    }
    color_format_ = VK_FORMAT_UNDEFINED;
    extent_ = {0, 0};
    depth_format_ = VK_FORMAT_UNDEFINED;
    present_pass_color_ = VK_FORMAT_UNDEFINED;
    pending_width_ = 0;
    pending_height_ = 0;
    rebuild_wanted_ = false;
    preferred_present_mode_ = VK_PRESENT_MODE_FIFO_KHR;
    present_mode_ = VK_PRESENT_MODE_FIFO_KHR;
}

} // namespace vk1
