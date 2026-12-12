#include "tools/vk/vk_context.hpp"

#include <algorithm>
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
    image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                  VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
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

    // The reticle's sample: four host-visible bytes, the one pixel the contrast rule reads.
    VkBufferCreateInfo centre{};
    centre.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    centre.size = 4;
    centre.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    centre.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo centre_allocation{};
    centre_allocation.usage = VMA_MEMORY_USAGE_AUTO;
    centre_allocation.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT |
                              VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo centre_info{};
    if (vmaCreateBuffer(allocator_, &centre, &centre_allocation, &centre_buffer_,
                        &centre_allocation_, &centre_info) != VK_SUCCESS) {
        log_failure("vmaCreateBuffer (centre sample)");
        return false;
    }
    centre_mapped_ = centre_info.pMappedData;
    centre_written_ = false;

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

    // The depth is sampled by any pass after the scene (the anime's ink is the first), so it
    // takes SAMPLED usage -- but only when the format has the feature. A device that cannot
    // sample it keeps a depth-only image, and `scene_depth_view()` answers null so the chain
    // binds its own stand-in instead of an image the device would refuse.
    VkFormatProperties depth_properties{};
    vkGetPhysicalDeviceFormatProperties(physical_device(), depth_format_, &depth_properties);
    scene_depth_sampled_ =
        (depth_properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0;
    if (!scene_depth_sampled_) {
        std::printf("[v1] scene: depth format %d cannot be sampled, no pass can read the depth\n",
                    static_cast<int>(depth_format_));
    }

    VkImageCreateInfo depth = image;
    depth.flags = 0;
    depth.format = depth_format_;
    depth.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                  (scene_depth_sampled_ ? VK_IMAGE_USAGE_SAMPLED_BIT : 0u);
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
    // Kept, not DONT_CARE as it was: a pass after this one reads it, so a discard would leave the
    // sampled depth undefined rather than the undrawn values the old chain never looked at.
    attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    // Read-only once the pass ends, which is the layout every chain pass samples it in. The
    // subpass's own reference below stays ATTACHMENT_OPTIMAL: that is while it is being drawn.
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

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
    // Both attachments become readable: the colour the chain's first pass copies, and the depth
    // the passes that ask for it sample. LATE_FRAGMENT_TESTS is where the depth writes land.
    dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
                                  | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
                                  | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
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
    scene_depth_sampled_ = false;
    if (centre_buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(allocator_, centre_buffer_, centre_allocation_);
        centre_buffer_ = VK_NULL_HANDLE;
        centre_allocation_ = VK_NULL_HANDLE;
        centre_mapped_ = nullptr;
        centre_written_ = false;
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

void Context::record_centre_sample(VkCommandBuffer cmd) {
    if (centre_buffer_ == VK_NULL_HANDLE || cmd == VK_NULL_HANDLE) {
        return;
    }
    // The pass left the image readable for the chain, so the copy takes it from there and
    // hands it back in the same layout the chain's first pass expects.
    VkImageMemoryBarrier to_transfer{};
    to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_transfer.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    to_transfer.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_transfer.image = scene_image_;
    to_transfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &to_transfer);

    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    // Past the reticle's own arm, not on it: the mark is drawn into this image, so the centre
    // pixel is the mark and not what it sits on. The default arm is nine pixels and grows with
    // the crosshair's length row, so the offset is a little further than that.
    const int32_t offset_x = std::min(static_cast<int32_t>(extent_.width) - 1,
                                      static_cast<int32_t>(extent_.width / 2) + 18);
    region.imageOffset = {offset_x, static_cast<int32_t>(extent_.height / 2), 0};
    region.imageExtent = {1, 1, 1};
    vkCmdCopyImageToBuffer(cmd, scene_image_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           centre_buffer_, 1, &region);

    VkImageMemoryBarrier back = to_transfer;
    back.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    back.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    back.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    back.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &back);
    centre_written_ = true;
}

bool Context::take_centre_sample(float rgb[3]) {
    if (centre_buffer_ == VK_NULL_HANDLE || centre_mapped_ == nullptr || !centre_written_) {
        return false;
    }
    // The frame's fence has signalled inside `begin_frame`, so the copy's bytes are the ones
    // written for the previous frame.
    vmaInvalidateAllocation(allocator_, centre_allocation_, 0, 4);
    const auto* bytes = static_cast<const uint8_t*>(centre_mapped_);
    // The scene image is linear UNORM: B8G8R8A8 on every surface V1 has run on, and the
    // other byte order handled so a machine with R8G8B8A8 is not a wrong colour.
    if (color_format_ == VK_FORMAT_R8G8B8A8_UNORM) {
        rgb[0] = static_cast<float>(bytes[0]) / 255.0f;
        rgb[1] = static_cast<float>(bytes[1]) / 255.0f;
        rgb[2] = static_cast<float>(bytes[2]) / 255.0f;
    } else {
        rgb[0] = static_cast<float>(bytes[2]) / 255.0f;
        rgb[1] = static_cast<float>(bytes[1]) / 255.0f;
        rgb[2] = static_cast<float>(bytes[0]) / 255.0f;
    }
    return true;
}

} // namespace vk1
