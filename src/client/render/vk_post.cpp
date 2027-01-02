#include "src/client/render/vk_post.hpp"

#include "src/client/render/vk_context.hpp"
#include "ui/godrays_math.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

// -----------------------------------------------------------------------------
// The frame walk: which passes run, in what order, and what each one reads.
//
// The order is `data/shaders.json`'s own, because two screen passes stack in the order a
// person put them in. The one expansion is `blur`: its entry is the last of six passes, the
// three downsamples and two upsamples the chain adds in front of it. That expansion is
// not a registry kind -- one switch whose effect needs six rects is still one effect.
//
// The lifecycle (create, resize, destroy) is vk_post_lifecycle.cpp's, the pass
// list is vk_post_effects.cpp's, and the chain's own objects are
// vk_post_setup.cpp's.
// -----------------------------------------------------------------------------

namespace vk1 {
namespace detail {

VkImageView PostChain::run(VkCommandBuffer cmd, const Frame& frame) {
    VkImageView source = context_->scene_color_view();
    if (passes_.empty()) {
        return source;
    }
    const VkDevice device = context_->device();
    // The slot this frame records into: its params buffers and sets are its own, because
    // the other slot's submission may still be reading its copies.
    const uint32_t slot = context_->frame_slot();
    const float width = static_cast<float>(frame.extent.width);
    const float height = static_cast<float>(frame.extent.height);
    bool history_written = false;
    int32_t target = 0;

    for (size_t i = 0; i < passes_.size(); ++i) {
        const Pass& pass = passes_[i];
        const bool godrays = pass.shader == "godrays";
        const bool godrays_blur = pass.shader == "godrays_blur";
        const bool haze = pass.shader == "haze";
        // The shader's own cutoff: below this visibility the march contributes nothing and
        // the pass would copy its input, so it is not recorded at all. The march
        // also needs the sun's shadow map; until it is set the pass stays
        // off rather than drawing against a blank.
        // The smear's own cutoff is stricter than the march's: it needs the sun's screen
        // position, so behind the camera or off-frame it contributes nothing.
        if (godrays_blur && frame.sun_smear_visibility <= 0.02f) {
            continue;
        }
        if ((godrays || godrays_blur || haze) && frame.sun_visibility <= 0.02f) {
            continue;
        }
        if (godrays && shadow_view_ == VK_NULL_HANDLE) {
            continue;
        }
        // No sampleable depth (MSAA on) means nothing to march to: say so, do not
        // draw a pass that would only copy its input.
        if ((godrays || haze) && context_->scene_depth_view() == VK_NULL_HANDLE) {
            if (!godrays_reported_) {
                godrays_reported_ = true;
                std::printf("[v1] %s: off, the scene depth cannot be sampled "
                            "(set MSAA 3D to Off)\n", pass.shader.c_str());
                std::fflush(stdout);
            }
            continue;
        }
        VkPipeline pipeline = pipeline_for(pass.shader, target_pass_);
        if (pipeline == VK_NULL_HANDLE) {
            continue;
        }
        PostParams params = pass.params;
        params.screen[0] = width;
        params.screen[1] = height;
        params.screen[2] = width > 0.0f ? 1.0f / width : 0.0f;
        params.screen[3] = height > 0.0f ? 1.0f / height : 0.0f;
        params.time[0] = frame.seconds;
        params.time[1] = static_cast<float>(frame_index_);
        if (godrays || haze) {
            // p[0..3]: view-projection. p[4]: camera and the sun's visibility.
            // p[5..7]: the shadow map's matrix rows; the haze takes the sun's direction.
            for (int c = 0; c < 4; ++c) {
                params.p[c][0] = frame.view_projection[c * 4 + 0];
                params.p[c][1] = frame.view_projection[c * 4 + 1];
                params.p[c][2] = frame.view_projection[c * 4 + 2];
                params.p[c][3] = frame.view_projection[c * 4 + 3];
            }
            params.p[4][0] = frame.camera_position[0];
            params.p[4][1] = frame.camera_position[1];
            params.p[4][2] = frame.camera_position[2];
            params.p[4][3] = frame.sun_visibility;
            if (godrays) {
                std::memcpy(params.p[5], frame.light_rows, sizeof(frame.light_rows));
            } else {
                std::memcpy(params.p[5], frame.sun_direction, sizeof(frame.sun_direction));
            }
            if (godrays && !godrays_reported_) {
                godrays_reported_ = true;
                std::printf("[v1] godrays: sun shadow map march, visibility %.2f, "
                            "direction %.2f,%.2f,%.2f\n",
                            static_cast<double>(frame.sun_visibility),
                            static_cast<double>(frame.sun_direction[0]),
                            static_cast<double>(frame.sun_direction[1]),
                            static_cast<double>(frame.sun_direction[2]));
                std::fflush(stdout);
            }
        } else if (godrays_blur) {
            // The smear's own params: the sun's screen position, the tap count the
            // quality row buys, and the visibility the frame computed. It needs no
            // shadow map, and MSAA does not gate it: without depth it reads colour.
            params.p[0][0] = frame.sun_uv[0];
            params.p[0][1] = frame.sun_uv[1];
            // Faint sources march coarsely, but only while faint: past ~0.3 the
            // rays are clearly on screen and a changing tap count would shimmer.
            const float smear_visibility = frame.sun_smear_visibility;
            // Faint sources march coarsely, but only while faint: past ~0.3 the
            // rays are clearly on screen and a changing tap count would shimmer.
            const float tap_scale =
                smear_visibility >= 0.3f ? 1.0f
                                          : std::max(0.1f, smear_visibility / 0.3f);
            params.p[0][2] = static_cast<float>(std::max(
                4, static_cast<int>(VoxelEngine::ray_samples(height, godrays_quality_, 0) *
                                    tap_scale)));
            params.p[0][3] = smear_visibility;
            params.p[1][0] = context_->scene_depth_view() != VK_NULL_HANDLE ? 1.0f : 0.0f;
            // A screen position's view direction is forward + x * right + y * up. The
            // projection's x, y and w rows hold those three, the first two scaled by
            // 1 / tan of the half angle, so dividing by the squared length inverts it.
            const float* vp = frame.view_projection;
            const float sx = vp[0] * vp[0] + vp[4] * vp[4] + vp[8] * vp[8];
            const float sy = vp[1] * vp[1] + vp[5] * vp[5] + vp[9] * vp[9];
            for (int c = 0; c < 3; ++c) {
                params.p[2][c] = vp[c * 4 + 3];
                params.p[3][c] = vp[c * 4 + 0] / sx;
                params.p[4][c] = vp[c * 4 + 1] / sy;
                params.p[5][c] = frame.sun_direction[c];
            }
            if (!godrays_reported_) {
                godrays_reported_ = true;
                std::printf("[v1] godrays: screen-space smear, sun at %.3f,%.3f, "
                            "visibility %.2f, %d taps\n",
                            static_cast<double>(frame.sun_uv[0]),
                            static_cast<double>(frame.sun_uv[1]),
                            static_cast<double>(smear_visibility),
                            static_cast<int>(params.p[0][2]));
                std::fflush(stdout);
            }
        }
        set_anime_depth_params(pass.shader == "anime", frame,
                               context_->scene_depth_view() != VK_NULL_HANDLE, params,
                               anime_reported_);
        std::memcpy(params_mapped_[slot][i], &params, sizeof(PostParams));
        vmaFlushAllocation(context_->allocator(), params_allocation_[slot][i], 0,
                           VK_WHOLE_SIZE);

        const VkImageView history = pass.history && history_read_ >= 0
                                        ? history_view_[history_read_]
                                        : blank_view_;
        // The sampler this pass reads through: each pass's own hint, not one
        // choice for the chain. `anime` and `grain` are nearest; the rest are
        // linear.
        const VkSampler pass_sampler =
            post_pass_nearest(pass.shader) ? sampler_nearest_ : sampler_;
        const bool has_depth = context_->scene_depth_view() != VK_NULL_HANDLE;
        const VkDescriptorImageInfo image_info[4] = {
            {pass_sampler, source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {pass_sampler, history, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {pass_sampler, has_depth ? context_->scene_depth_view() : blank_view_,
             has_depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
                       : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            // The shadow map is D32 depth: nearest only, and read through the
            // depth-stencil layout the pass leaves it in.
            {sampler_nearest_,
             shadow_view_ != VK_NULL_HANDLE ? shadow_view_ : blank_view_,
             shadow_view_ != VK_NULL_HANDLE
                 ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
                 : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        };
        VkDescriptorBufferInfo buffer_info{params_buffer_[slot][i], 0, sizeof(PostParams)};
        VkWriteDescriptorSet writes[5]{};
        for (int32_t w = 0; w < 5; ++w) {
            writes[w].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[w].dstSet = pass_set_[slot][i];
            writes[w].dstBinding = static_cast<uint32_t>(w);
            writes[w].descriptorCount = 1;
            if (w == 1) {
                writes[w].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                writes[w].pBufferInfo = &buffer_info;
            } else {
                writes[w].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                // Binding -> image_info: 0 scene, 2 history, 3 depth, 4 sun shadow.
                writes[w].pImageInfo =
                    &image_info[w == 0 ? 0 : w == 2 ? 1 : w == 3 ? 2 : 3];
            }
        }
        vkUpdateDescriptorSets(device, 5, writes, 0, nullptr);

        VkClearValue clear{};
        clear.color.float32[3] = 1.0f;
        VkRenderPassBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        begin.renderPass = target_pass_;
        begin.framebuffer = target_framebuffer_[target];
        begin.renderArea.extent = frame.extent;
        begin.clearValueCount = 1;
        begin.pClearValues = &clear;
        vkCmdBeginRenderPass(cmd, &begin, VK_SUBPASS_CONTENTS_INLINE);
        {
            VkViewport vp{};
            vp.width = static_cast<float>(frame.extent.width);
            vp.height = static_cast<float>(frame.extent.height);
            vp.maxDepth = 1.0f;
            VkRect2D sc{};
            sc.extent = frame.extent;
            vkCmdSetViewport(cmd, 0, 1, &vp);
            vkCmdSetScissor(cmd, 0, 1, &sc);
        }
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1,
                                &pass_set_[slot][i], 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRenderPass(cmd);
        context_->record_gpu_pass(i < pass_ids_.size() ? pass_ids_[i] : pass.shader);

        source = target_view_[target];
        target ^= 1;
        history_written = history_written || pass.history;
    }
    if (history_written) {
        write_history(cmd, source);
    }
    ++frame_index_;
    return source;
}

void PostChain::write_history(VkCommandBuffer cmd, VkImageView source) {
    const int32_t destination = history_read_ < 0 ? 0 : history_read_ ^ 1;
    const VkImage source_image = source == target_view_[0] ? target_image_[0]
                                 : source == target_view_[1] ? target_image_[1]
                                 : context_->scene_color_image();
    VkImageMemoryBarrier barriers[2]{};
    barriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barriers[0].oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barriers[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barriers[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barriers[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barriers[0].image = source_image;
    barriers[0].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    barriers[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barriers[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barriers[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barriers[1].oldLayout = history_valid_[destination] ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                                        : VK_IMAGE_LAYOUT_UNDEFINED;
    barriers[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barriers[1].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barriers[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barriers[1].image = history_image_[destination];
    barriers[1].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    barriers[1].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barriers[1].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 2,
                         barriers);

    const VkExtent2D extent = context_->scene_extent();
    VkImageCopy copy{};
    copy.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.extent = {extent.width, extent.height, 1};
    vkCmdCopyImage(cmd, source_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   history_image_[destination], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

    barriers[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barriers[0].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barriers[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barriers[0].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barriers[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barriers[1].newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barriers[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barriers[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 2,
                         barriers);

    history_valid_[destination] = true;
    history_read_ = destination;
}

void PostChain::composite(VkCommandBuffer cmd, VkExtent2D extent, VkImageView source) {
    VkPipeline pipeline = pipeline_for("post", context_->render_pass());
    // The recording slot's own set and params buffer, for the same reason `run` uses them.
    const uint32_t slot = context_->frame_slot();
    if (pipeline == VK_NULL_HANDLE || composite_set_[slot] == VK_NULL_HANDLE) {
        return;
    }
    const VkDescriptorImageInfo image_info[4] = {
        {sampler_, source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {sampler_, blank_view_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {sampler_, blank_view_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {sampler_, blank_view_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    };
    VkDescriptorBufferInfo buffer_info{params_buffer_[slot][0], 0, sizeof(PostParams)};
    VkWriteDescriptorSet writes[5]{};
    for (int32_t w = 0; w < 5; ++w) {
        writes[w].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[w].dstSet = composite_set_[slot];
        writes[w].dstBinding = static_cast<uint32_t>(w);
        writes[w].descriptorCount = 1;
        if (w == 1) {
            writes[w].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            writes[w].pBufferInfo = &buffer_info;
        } else {
            writes[w].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[w].pImageInfo =
                &image_info[w == 0 ? 0 : w == 2 ? 1 : w == 3 ? 2 : 3];
        }
    }
    vkUpdateDescriptorSets(context_->device(), 5, writes, 0, nullptr);

    VkViewport viewport{};
    viewport.width = static_cast<float>(extent.width);
    viewport.height = static_cast<float>(extent.height);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    VkRect2D scissor{};
    scissor.extent = extent;
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1,
                            &composite_set_[slot], 0, nullptr);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}

} // namespace detail
} // namespace vk1
