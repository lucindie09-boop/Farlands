#include "tools/vk/vk_context.hpp"

#include <algorithm>
#include <cstdio>

// The block of the frame the reticle's contrast reads. The longest row it can draw is far
// shorter than this, and a copy of a 192 x 192 block is a few hundred kilobytes a frame.
constexpr int32_t kFrameTileSide = 192;

// -----------------------------------------------------------------------------
// V1's scene target: the image the world draws into, apart from the one presented.
//
// One extra image and one extra pass buy the whole post-effect layer: a pass can read
// the frame it is about to change, which a presentable image in PRESENT_SRC_KHR cannot
// be asked to do. The scene pass ends in SHADER_READ_ONLY_OPTIMAL so the chain's first
// pass samples it without a barrier of its own, and the present pass then draws the
// chain's last picture into the swapchain image.
//
// Both are recreated with the swapchain, because both are the window's size -- but the
// PASS is not. A render pass names its attachments' formats and sample count; a
// framebuffer names their size. A resize changes only the size, so the pass survives it,
// and every pipeline built against the pass survives with it. That is the fix for the
// crash the 11-12 December dumps showed, not a workaround for it: before, each resize
// destroyed the pass and the sky, clouds, overlay, chunk, water and far-field pipelines
// kept drawing with a handle to a freed object.
//
// MSAA 3D lives here too. Above one sample the colour attachment is a second, multisampled
// image and the pass resolves it into `scene_image_`, which stays single-sample so the
// chain, the reticle's one-pixel read and `--shot` are unchanged. The depth has no resolve
// -- Vulkan resolves colour only -- so the multisampled depth is an attachment and nothing
// reads it back; a chain pass that samples depth binds its own stand-in, as it already does
// on a device whose depth format cannot be sampled.
// -----------------------------------------------------------------------------

namespace vk1 {

namespace {

// The highest of the counts that BOTH the colour and the depth attachment can take. A
// device that offers 8x colour and 4x depth can do 4x of the pair, and a pipeline is built
// for the pair, so the smaller list is the one that decides.
VkSampleCountFlagBits pick_samples(const VkPhysicalDeviceLimits& limits, uint32_t wanted) {
    const VkSampleCountFlags both =
        limits.framebufferColorSampleCounts & limits.framebufferDepthSampleCounts;
    if (wanted >= 8 && (both & VK_SAMPLE_COUNT_8_BIT) != 0) return VK_SAMPLE_COUNT_8_BIT;
    if (wanted >= 4 && (both & VK_SAMPLE_COUNT_4_BIT) != 0) return VK_SAMPLE_COUNT_4_BIT;
    if (wanted >= 2 && (both & VK_SAMPLE_COUNT_2_BIT) != 0) return VK_SAMPLE_COUNT_2_BIT;
    return VK_SAMPLE_COUNT_1_BIT;
}

} // namespace

bool Context::create_scene_resources() {
    destroy_scene_attachments();

    const VkSampleCountFlagBits samples = scene_samples_;

    VkImageCreateInfo image{};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = color_format_;
    image.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;  // two views, see below
    image.extent = {extent_.width, extent_.height, 1};
    image.mipLevels = 1;
    image.arrayLayers = 1;
    // The resolve target, always: this is the image the chain samples and `--shot` reads,
    // whatever the scene's own sample count is.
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

    // The reticle's sample: the block of the frame around the centre, host-visible, because
    // every pixel of the mark reads the pixel behind itself. One a slot: the GPU writes it
    // during the frame and the host reads it two frames later.
    for (uint32_t slot = 0; slot < kFrameSlots; ++slot) {
        VkBufferCreateInfo tile{};
        tile.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        tile.size = static_cast<VkDeviceSize>(kFrameTileSide) * kFrameTileSide * 4;
        tile.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        tile.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        VmaAllocationCreateInfo tile_allocation{};
        tile_allocation.usage = VMA_MEMORY_USAGE_AUTO;
        tile_allocation.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT |
                                VMA_ALLOCATION_CREATE_MAPPED_BIT;
        VmaAllocationInfo tile_info{};
        if (vmaCreateBuffer(allocator_, &tile, &tile_allocation, &tile_buffer_[slot],
                            &tile_allocation_[slot], &tile_info) != VK_SUCCESS) {
            log_failure("vmaCreateBuffer (frame tile)");
            return false;
        }
        tile_mapped_[slot] = tile_info.pMappedData;
        tile_written_[slot] = false;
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
    // The 3D shaders write linear light, as the game's do, so their view is the encoded one:
    // `scene_render_view_` is the sRGB view of `scene_image_`, the pass's colour attachment at
    // one sample and its resolve attachment above one. `scene_view_` stays the UNORM view the
    // chain and reticle sample.
    const VkFormat encoded = color_format_ == VK_FORMAT_B8G8R8A8_UNORM ? VK_FORMAT_B8G8R8A8_SRGB
                             : color_format_ == VK_FORMAT_R8G8B8A8_UNORM ? VK_FORMAT_R8G8B8A8_SRGB
                             : color_format_;
    view.format = encoded;
    if (vkCreateImageView(device_, &view, nullptr, &scene_render_view_) != VK_SUCCESS) {
        log_failure("vkCreateImageView (scene render)");
        return false;
    }

    if (samples != VK_SAMPLE_COUNT_1_BIT) {
        VkImageCreateInfo msaa = image;
        // Created with the encoded format the pass writes into: this image is never sampled,
        // only resolved, so it needs no second view and no MUTABLE_FORMAT flag.
        msaa.flags = 0;
        msaa.format = encoded;
        msaa.samples = samples;
        // Colour only, and sampled by nothing: the resolve is what survives the pass.
        msaa.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (vmaCreateImage(allocator_, &msaa, &allocation, &scene_msaa_image_,
                           &scene_msaa_allocation_, nullptr) != VK_SUCCESS) {
            log_failure("vmaCreateImage (scene msaa colour)");
            return false;
        }
        view.image = scene_msaa_image_;
        view.format = encoded;
        if (vkCreateImageView(device_, &view, nullptr, &scene_msaa_view_) != VK_SUCCESS) {
            log_failure("vkCreateImageView (scene msaa colour)");
            return false;
        }
    }

    // The depth is sampled by any pass after the scene (the anime's ink is the first), so at
    // one sample it takes SAMPLED usage -- but only when the format has the feature. A device
    // that cannot sample it keeps a depth-only image, and `scene_depth_view()` answers null so
    // the chain binds its own stand-in instead. Above one sample the SAMPLED bit stays too:
    // Hi-Z's compute resolve texelFetches it, and the usage costs the attachment nothing.
    VkFormatProperties depth_properties{};
    vkGetPhysicalDeviceFormatProperties(physical_device(), depth_format_, &depth_properties);
    const bool can_sample_depth =
        (depth_properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0;
    scene_depth_can_sample_ = can_sample_depth;
    scene_depth_sampled_ = can_sample_depth && samples == VK_SAMPLE_COUNT_1_BIT;
    if (samples == VK_SAMPLE_COUNT_1_BIT && !can_sample_depth) {
        std::printf("[v1] scene: depth format %d cannot be sampled, no pass can read the depth\n",
                    static_cast<int>(depth_format_));
    }

    VkImageCreateInfo depth = image;
    depth.flags = 0;
    depth.format = depth_format_;
    depth.samples = samples;
    depth.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
                  (can_sample_depth ? VK_IMAGE_USAGE_SAMPLED_BIT : 0u);
    VkImage* depth_image = samples == VK_SAMPLE_COUNT_1_BIT ? &scene_depth_image_
                                                            : &scene_msaa_depth_image_;
    VmaAllocation* depth_allocation = samples == VK_SAMPLE_COUNT_1_BIT
                                          ? &scene_depth_allocation_
                                          : &scene_msaa_depth_allocation_;
    if (vmaCreateImage(allocator_, &depth, &allocation, depth_image, depth_allocation,
                       nullptr) != VK_SUCCESS) {
        log_failure("vmaCreateImage (scene depth)");
        return false;
    }
    view.image = *depth_image;
    view.format = depth_format_;
    view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    VkImageView* depth_view = samples == VK_SAMPLE_COUNT_1_BIT ? &scene_depth_view_
                                                               : &scene_msaa_depth_view_;
    if (vkCreateImageView(device_, &view, nullptr, depth_view) != VK_SUCCESS) {
        log_failure("vkCreateImageView (scene depth)");
        return false;
    }

    // The pass, kept across a resize. It names the colour format and the sample count and
    // nothing about the size, so those two are what a rebuild follows.
    const bool pass_matches = scene_pass_ != VK_NULL_HANDLE && scene_pass_color_ == encoded &&
                              scene_pass_samples_ == samples;
    if (!pass_matches) {
        if (scene_pass_ != VK_NULL_HANDLE) {
            vkDestroyRenderPass(device_, scene_pass_, nullptr);
            scene_pass_ = VK_NULL_HANDLE;
        }

        // Colour, depth, and the resolve target when there is one (attachment 2).
        VkAttachmentDescription attachments[3]{};
        // Colour: cleared to the sky each frame. Above one sample it is stored as discarded and
        // resolved, and the resolve target is the image left readable for the effect chain.
        attachments[0].format = encoded;
        attachments[0].samples = samples;
        attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[0].storeOp = samples == VK_SAMPLE_COUNT_1_BIT ? VK_ATTACHMENT_STORE_OP_STORE
                                                                 : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[0].finalLayout = samples == VK_SAMPLE_COUNT_1_BIT
                                         ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                         : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachments[1].format = depth_format_;
        attachments[1].samples = samples;
        attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        // Kept, not DONT_CARE as it was: a pass after this one reads it, so a discard would leave
        // the sampled depth undefined rather than the undrawn values the old chain never looked at.
        attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        // Read-only once the pass ends, which is the layout every chain pass samples it in. The
        // subpass's own reference below stays ATTACHMENT_OPTIMAL: that is while it is being drawn.
        // Above one sample nothing can sample it, so it just goes back to an attachment layout.
        attachments[1].finalLayout = samples == VK_SAMPLE_COUNT_1_BIT
                                         ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
                                         : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        // The resolve target is an ATTACHMENT in its own right -- attachment 2 -- and not a
        // framebuffer-free extra: `pResolveAttachments` names an index into pAttachments, and a
        // pass whose resolve index names a slot it does not describe is invalid. The resolve
        // attachment must share the colour attachment's format, so it is the sRGB view of
        // `scene_image_`; the chain then samples the UNORM view of the resolved bytes.
        const bool resolving = samples != VK_SAMPLE_COUNT_1_BIT;
        if (resolving) {
            attachments[2].format = encoded;
            attachments[2].samples = VK_SAMPLE_COUNT_1_BIT;
            attachments[2].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            attachments[2].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            attachments[2].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            attachments[2].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            attachments[2].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            attachments[2].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }

        VkAttachmentReference color_reference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference depth_reference{1,
                                              VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkAttachmentReference resolve_reference{2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};

        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color_reference;
        subpass.pDepthStencilAttachment = &depth_reference;
        subpass.pResolveAttachments = resolving ? &resolve_reference : nullptr;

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
        info.attachmentCount = resolving ? 3u : 2u;
        info.pAttachments = attachments;
        info.subpassCount = 1;
        info.pSubpasses = &subpass;
        info.dependencyCount = 2;
        info.pDependencies = dependencies;
        if (vkCreateRenderPass(device_, &info, nullptr, &scene_pass_) != VK_SUCCESS) {
            log_failure("vkCreateRenderPass (scene)");
            return false;
        }
        scene_pass_color_ = encoded;
        scene_pass_samples_ = samples;
        // The one thing a scene pipeline watches. It moves only here.
        ++scene_pass_generation_;
    }

    // The framebuffer names one view per attachment the pass describes, in that order: the
    // colour the pass draws into (the MSAA image above one sample, the scene image at one),
    // the depth, and -- above one sample -- the sRGB view of the scene image it resolves into.
    const bool resolving = samples != VK_SAMPLE_COUNT_1_BIT;
    const VkImageView color_view = resolving ? scene_msaa_view_ : scene_render_view_;
    const VkImageView views[] = {color_view, *depth_view, scene_render_view_};
    VkFramebufferCreateInfo framebuffer{};
    framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    framebuffer.renderPass = scene_pass_;
    framebuffer.attachmentCount = resolving ? 3u : 2u;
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

bool Context::set_sample_count(uint32_t samples) {
    if (device_ == VK_NULL_HANDLE || physical_device_ == VK_NULL_HANDLE) {
        return false;
    }
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical_device_, &properties);
    const VkSampleCountFlagBits wanted = pick_samples(properties.limits, samples);
    if (wanted == scene_samples_) {
        return wanted != VK_SAMPLE_COUNT_1_BIT;
    }
    // Nothing may be recording against the images this is about to destroy. One frame in
    // flight makes that the previous frame's fence, which the settings rows wait for before
    // applying the choice; the presentation engine never reads the scene target.
    wait_frame();
    scene_samples_ = wanted;
    sample_count_ = static_cast<uint32_t>(wanted);
    // Destroying the pass is what makes the rebuild take the new count: it is the pass's
    // sample count that changes, and with it the generation every scene pipeline follows.
    destroy_scene_resources();
    if (!create_scene_resources()) {
        // Put the one-sample target back rather than leaving the run with no scene at all.
        scene_samples_ = VK_SAMPLE_COUNT_1_BIT;
        sample_count_ = 1;
        destroy_scene_resources();
        create_scene_resources();
        return false;
    }
    std::printf("[v1] msaa: %u samples\n", sample_count_);
    std::fflush(stdout);
    return sample_count_ > 1;
}

void Context::destroy_scene_attachments() {
    if (device_ == VK_NULL_HANDLE) {
        return;
    }
    if (scene_framebuffer_ != VK_NULL_HANDLE) {
        vkDestroyFramebuffer(device_, scene_framebuffer_, nullptr);
        scene_framebuffer_ = VK_NULL_HANDLE;
    }
    if (scene_render_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device_, scene_render_view_, nullptr);
        scene_render_view_ = VK_NULL_HANDLE;
    }
    if (scene_msaa_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device_, scene_msaa_view_, nullptr);
        scene_msaa_view_ = VK_NULL_HANDLE;
    }
    if (scene_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device_, scene_view_, nullptr);
        scene_view_ = VK_NULL_HANDLE;
    }
    if (scene_depth_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device_, scene_depth_view_, nullptr);
        scene_depth_view_ = VK_NULL_HANDLE;
    }
    if (scene_msaa_depth_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device_, scene_msaa_depth_view_, nullptr);
        scene_msaa_depth_view_ = VK_NULL_HANDLE;
    }
    scene_depth_sampled_ = false;
    for (uint32_t slot = 0; slot < kFrameSlots; ++slot) {
        if (tile_buffer_[slot] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(allocator_, tile_buffer_[slot], tile_allocation_[slot]);
            tile_buffer_[slot] = VK_NULL_HANDLE;
            tile_allocation_[slot] = VK_NULL_HANDLE;
            tile_mapped_[slot] = nullptr;
            tile_written_[slot] = false;
        }
    }
    if (scene_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(allocator_, scene_image_, scene_allocation_);
        scene_image_ = VK_NULL_HANDLE;
        scene_allocation_ = VK_NULL_HANDLE;
    }
    if (scene_msaa_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(allocator_, scene_msaa_image_, scene_msaa_allocation_);
        scene_msaa_image_ = VK_NULL_HANDLE;
        scene_msaa_allocation_ = VK_NULL_HANDLE;
    }
    if (scene_depth_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(allocator_, scene_depth_image_, scene_depth_allocation_);
        scene_depth_image_ = VK_NULL_HANDLE;
        scene_depth_allocation_ = VK_NULL_HANDLE;
    }
    if (scene_msaa_depth_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(allocator_, scene_msaa_depth_image_, scene_msaa_depth_allocation_);
        scene_msaa_depth_image_ = VK_NULL_HANDLE;
        scene_msaa_depth_allocation_ = VK_NULL_HANDLE;
    }
}

void Context::destroy_scene_resources() {
    if (device_ == VK_NULL_HANDLE) {
        return;
    }
    destroy_scene_attachments();
    if (scene_pass_ != VK_NULL_HANDLE) {
        vkDestroyRenderPass(device_, scene_pass_, nullptr);
        scene_pass_ = VK_NULL_HANDLE;
    }
    // The next create builds a pass: the format and the sample count it is compared against
    // must not survive the one that is gone.
    scene_pass_color_ = VK_FORMAT_UNDEFINED;
    scene_pass_samples_ = VK_SAMPLE_COUNT_1_BIT;
}

void Context::record_frame_tile(VkCommandBuffer cmd) {
    const uint32_t slot = active_slot_;
    if (slot >= kFrameSlots || tile_buffer_[slot] == VK_NULL_HANDLE || cmd == VK_NULL_HANDLE ||
        extent_.width == 0) {
        return;
    }
    // The block around the screen's centre, as large as the frame allows: the reticle is drawn
    // there, and its longest row is far shorter than this. A window smaller than the block gets
    // the whole window.
    const int32_t screen_w = static_cast<int32_t>(extent_.width);
    const int32_t screen_h = static_cast<int32_t>(extent_.height);
    tile_width_ = std::min(kFrameTileSide, screen_w);
    tile_height_ = std::min(kFrameTileSide, screen_h);
    tile_origin_x_ = std::clamp(screen_w / 2 - tile_width_ / 2, 0, screen_w - tile_width_);
    tile_origin_y_ = std::clamp(screen_h / 2 - tile_height_ / 2, 0, screen_h - tile_height_);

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
    region.imageOffset = {tile_origin_x_, tile_origin_y_, 0};
    region.imageExtent = {static_cast<uint32_t>(tile_width_),
                          static_cast<uint32_t>(tile_height_), 1};
    vkCmdCopyImageToBuffer(cmd, scene_image_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           tile_buffer_[slot], 1, &region);

    VkImageMemoryBarrier back = to_transfer;
    back.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    back.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    back.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    back.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &back);
    tile_written_[slot] = true;
}

bool Context::take_frame_tile(FrameTile& tile) {
    const uint32_t slot = active_slot_;
    if (slot >= kFrameSlots || tile_buffer_[slot] == VK_NULL_HANDLE ||
        tile_mapped_[slot] == nullptr || !tile_written_[slot]) {
        return false;
    }
    // This slot's fence has signalled inside `begin_frame`, so the copy's bytes are the ones
    // its last frame wrote -- two frames old, which a reticle cannot tell.
    vmaInvalidateAllocation(allocator_, tile_allocation_[slot], 0, VK_WHOLE_SIZE);
    tile.bytes = static_cast<const uint8_t*>(tile_mapped_[slot]);
    tile.width = tile_width_;
    tile.height = tile_height_;
    tile.origin_x = tile_origin_x_;
    tile.origin_y = tile_origin_y_;
    tile.rgba_order = color_format_ == VK_FORMAT_R8G8B8A8_UNORM;
    return tile.width > 0 && tile.height > 0;
}

} // namespace vk1
