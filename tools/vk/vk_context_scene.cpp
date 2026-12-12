#include "tools/vk/vk_context.hpp"

#include <cstdio>

// -----------------------------------------------------------------------------
// V1's scene target: the image the world draws into, apart from the one presented.
//
// One extra image and one extra pass buy the whole post-effect layer: a pass can read
// the frame it is about to change, which a presentable image in PRESENT_SRC_KHR cannot
// be asked to do. The scene pass ends in SHADER_READ_ONLY_OPTIMAL so the chain's first
// pass samples it without a barrier of its own, and the present pass then draws the
// chain's last picture into the swapchain image.
//
// Both are recreated with the swapchain, because both are the window's size.
// -----------------------------------------------------------------------------

namespace vk1 {

bool Context::create_scene_resources() {
    destroy_scene_resources();

    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = color_format_;
    image.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;  // two views, see below
    image.extent = {extent_.width, extent_.height, 1};
    image.mipLevels = 1;
    image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO;
    allocation.flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
    if (vmaCreateImage(allocator_, &image, &allocation, &scene_image_, &scene_allocation_,
                       nullptr) != VK_SUCCESS) {
        log_failure("vmaCreateImage (scene colour)");
        return false;
    }

    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = scene_image_;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = color_format_;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(device_, &view, nullptr, &scene_view_) != VK_SUCCESS) {
        log_failure("vkCreateImageView (scene colour)");
        return false;
    }
    // The 3D shaders write linear light, as the game's do: this view encodes it.
    const VkFormat encoded = color_format_ == VK_FORMAT_B8G8R8A8_UNORM ? VK_FORMAT_B8G8R8A8_SRGB
                             : color_format_ == VK_FORMAT_R8G8B8A8_UNORM ? VK_FORMAT_R8G8B8A8_SRGB
                             : color_format_;
    view.format = encoded;
    if (vkCreateImageView(device_, &view, nullptr, &scene_render_view_) != VK_SUCCESS) {
        log_failure("vkCreateImageView (scene render)");
        return false;
    }

    VkImageCreateInfo depth = image;
    depth.flags = 0;
    depth.format = depth_format_;
    depth.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (vmaCreateImage(allocator_, &depth, &allocation, &scene_depth_image_,
                       &scene_depth_allocation_, nullptr) != VK_SUCCESS) {
        log_failure("vmaCreateImage (scene depth)");
        return false;
    }
    view.image = scene_depth_image_;
    view.format = depth_format_;
    view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(device_, &view, nullptr, &scene_depth_view_) != VK_SUCCESS) {
        log_failure("vkCreateImageView (scene depth)");
        return false;
    }

    VkAttachmentDescription attachments[2]{};
    // Colour: cleared to the sky each frame, and left readable for the effect chain.
    attachments[0].format = encoded;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    attachments[1].format = depth_format_;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference color_reference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depth_reference{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color_reference;
    subpass.pDepthStencilAttachment = &depth_reference;

    // First use of the image each frame is a clear, so nothing is waited on going in; the
    // way out waits for the colour writes to be readable, which is the chain's first read.
    VkSubpassDependency dependencies[2]{};
    dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[0].dstSubpass = 0;
    dependencies[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
                                 | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
                                  | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dependencies[1].srcSubpass = 0;
    dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

    VkRenderPassCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    info.attachmentCount = 2;
    info.pAttachments = attachments;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    info.dependencyCount = 2;
    info.pDependencies = dependencies;
    if (vkCreateRenderPass(device_, &info, nullptr, &scene_pass_) != VK_SUCCESS) {
        log_failure("vkCreateRenderPass (scene)");
        return false;
    }

    const VkImageView views[] = {scene_render_view_, scene_depth_view_};
    VkFramebufferCreateInfo framebuffer{};
    framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    framebuffer.renderPass = scene_pass_;
    framebuffer.attachmentCount = 2;
    framebuffer.pAttachments = views;
    framebuffer.width = extent_.width;
    framebuffer.height = extent_.height;
    framebuffer.layers = 1;
    if (vkCreateFramebuffer(device_, &framebuffer, nullptr, &scene_framebuffer_) != VK_SUCCESS) {
        log_failure("vkCreateFramebuffer (scene)");
        return false;
    }
    return true;
}

void Context::destroy_scene_resources() {
    if (device_ == VK_NULL_HANDLE) {
        return;
    }
    if (scene_framebuffer_ != VK_NULL_HANDLE) {
        vkDestroyFramebuffer(device_, scene_framebuffer_, nullptr);
        scene_framebuffer_ = VK_NULL_HANDLE;
    }
    if (scene_pass_ != VK_NULL_HANDLE) {
        vkDestroyRenderPass(device_, scene_pass_, nullptr);
        scene_pass_ = VK_NULL_HANDLE;
    }
    if (scene_render_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device_, scene_render_view_, nullptr);
        scene_render_view_ = VK_NULL_HANDLE;
    }
    if (scene_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device_, scene_view_, nullptr);
        scene_view_ = VK_NULL_HANDLE;
    }
    if (scene_depth_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device_, scene_depth_view_, nullptr);
        scene_depth_view_ = VK_NULL_HANDLE;
    }
    if (scene_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(allocator_, scene_image_, scene_allocation_);
        scene_image_ = VK_NULL_HANDLE;
        scene_allocation_ = VK_NULL_HANDLE;
    }
    if (scene_depth_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(allocator_, scene_depth_image_, scene_depth_allocation_);
        scene_depth_image_ = VK_NULL_HANDLE;
        scene_depth_allocation_ = VK_NULL_HANDLE;
    }
}

} // namespace vk1
