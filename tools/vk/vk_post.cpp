#include "tools/vk/vk_post.hpp"

#include "render/screen_effects.hpp"
#include "tools/vk/vk_context.hpp"
#include "ui/godrays_math.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

// -----------------------------------------------------------------------------
// The frame walk: which passes run, in what order, and what each one reads.
//
// The order is `data/shaders.json`'s own, because two screen passes stack in the order a
// person put them in. The one expansion is `blur`: its entry is the last of six passes, the
// three downsamples and two upsamples the game's BlurChain adds in front of it. That chain is
// not a registry kind -- one switch whose effect needs six rects is still one effect.
// -----------------------------------------------------------------------------

namespace vk1 {
namespace detail {

namespace effects = farlands::render::effects;

bool PostChain::create(Context& context, const char* shader_dir, std::string& why) {
    context_ = &context;
    shader_dir_ = shader_dir != nullptr ? shader_dir : "bin/vk";
    if (!create_pipelines(why)) {
        return false;
    }
    if (!create_targets()) {
        why = "post targets";
        return false;
    }
    if (!create_history()) {
        why = "post history";
        return false;
    }
    extent_ = context.scene_extent();
    // The composite draws into the present pass, so its pipeline is built against that pass
    // and not the chain's own.
    if (pipeline_for("post", context.render_pass()) == VK_NULL_HANDLE) {
        why = "post composite pipeline";
        return false;
    }
    return true;
}

void PostChain::ensure_size(VkExtent2D extent) {
    if (context_ == nullptr) {
        return;
    }
    const VkExtent2D scene = context_->scene_extent();
    if (scene.width == extent_.width && scene.height == extent_.height) {
        return;
    }
    vkDeviceWaitIdle(context_->device());
    destroy_targets();
    extent_ = scene;
    if (!create_targets() || !create_history()) {
        std::fprintf(stderr, "post: targets did not rebuild for %ux%u\n", scene.width,
                     scene.height);
    }
}

void PostChain::destroy() {
    if (context_ == nullptr) {
        return;
    }
    vkDeviceWaitIdle(context_->device());
    const VkDevice device = context_->device();
    for (Pipeline& pipeline : pipelines_) {
        if (pipeline.pipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(device, pipeline.pipeline, nullptr);
        }
    }
    pipelines_.clear();
    for (int32_t i = 0; i < kMaxPasses; ++i) {
        if (params_buffer_[i] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), params_buffer_[i], params_allocation_[i]);
            params_buffer_[i] = VK_NULL_HANDLE;
            params_allocation_[i] = VK_NULL_HANDLE;
            params_mapped_[i] = nullptr;
        }
    }
    if (pool_ != VK_NULL_HANDLE) vkDestroyDescriptorPool(device, pool_, nullptr);
    if (layout_ != VK_NULL_HANDLE) vkDestroyPipelineLayout(device, layout_, nullptr);
    if (set_layout_ != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(device, set_layout_, nullptr);
    if (sampler_ != VK_NULL_HANDLE) vkDestroySampler(device, sampler_, nullptr);
    if (sampler_nearest_ != VK_NULL_HANDLE) vkDestroySampler(device, sampler_nearest_, nullptr);
    destroy_targets();
    context_ = nullptr;
}

void PostChain::destroy_targets() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    for (int32_t i = 0; i < 2; ++i) {
        if (target_framebuffer_[i] != VK_NULL_HANDLE) {
            vkDestroyFramebuffer(device, target_framebuffer_[i], nullptr);
            target_framebuffer_[i] = VK_NULL_HANDLE;
        }
        if (target_view_[i] != VK_NULL_HANDLE) {
            vkDestroyImageView(device, target_view_[i], nullptr);
            target_view_[i] = VK_NULL_HANDLE;
        }
        if (target_image_[i] != VK_NULL_HANDLE) {
            vmaDestroyImage(context_->allocator(), target_image_[i], target_allocation_[i]);
            target_image_[i] = VK_NULL_HANDLE;
            target_allocation_[i] = VK_NULL_HANDLE;
        }
        if (history_view_[i] != VK_NULL_HANDLE) {
            vkDestroyImageView(device, history_view_[i], nullptr);
            history_view_[i] = VK_NULL_HANDLE;
        }
        if (history_image_[i] != VK_NULL_HANDLE) {
            vmaDestroyImage(context_->allocator(), history_image_[i], history_allocation_[i]);
            history_image_[i] = VK_NULL_HANDLE;
            history_allocation_[i] = VK_NULL_HANDLE;
        }
        history_valid_[i] = false;
    }
    if (target_pass_ != VK_NULL_HANDLE) {
        vkDestroyRenderPass(device, target_pass_, nullptr);
        target_pass_ = VK_NULL_HANDLE;
    }
    if (blank_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, blank_view_, nullptr);
        blank_view_ = VK_NULL_HANDLE;
    }
    if (blank_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), blank_image_, blank_allocation_);
        blank_image_ = VK_NULL_HANDLE;
        blank_allocation_ = VK_NULL_HANDLE;
    }
    history_read_ = -1;
}

void PostChain::default_params(const std::string& id, PostParams& params) {
    if (id == "blur_downsample" || id == "blur") {
        // blur_amount 0.2 and blur_radius 1.8 from the registry; the scale is the caller's.
        params.p[0][0] = 1.0f;
        params.p[0][1] = 1.8f;
        params.p[0][2] = 0.2f;
    } else if (id == "crt") {
        params.p[0][0] = 0.0f;   // curvature
        params.p[0][1] = 0.5f;   // corner rounding
        params.p[0][2] = 4.0f;   // picture scale
        params.p[0][3] = 0.55f;  // scanline depth
        params.p[1][0] = 0.5f;   // beam softness
        params.p[1][1] = 0.15f;  // mask strength
        params.p[1][2] = 1.0f;   // mask pitch
        params.p[1][3] = 0.0025f;  // convergence
        params.p[2][0] = 0.7f;   // glow
        params.p[2][1] = 1.0f;   // glow radius
        params.p[2][2] = 0.3f;   // vignette
        params.p[2][3] = 1.05f;  // brightness
        params.p[3][0] = 1.0f;   // contrast
        params.p[3][1] = 1.1f;   // saturation
        params.p[3][2] = 0.04f;  // mains hum
    } else if (id == "grain") {
        params.p[0][0] = 0.15f;  // strength
        params.p[0][1] = 1.0f;   // size, in pixels
        params.p[0][2] = 0.0f;   // animated
    } else if (id == "phosphor") {
        params.p[0][0] = 0.8f;   // retention
        params.p[0][1] = 0.12f;  // burn threshold
        params.p[0][2] = 0.4f;   // glow spread
        params.p[0][3] = 1.0f;   // bright holds longer
    } else if (id == "invert") {
        params.p[0][0] = 1.0f;  // amount, the registry's default
    } else if (id == "sepia") {
        params.p[0][0] = 1.0f;  // amount
    } else if (id == "anime") {
        // The registry's own seven defaults: flat colour 0.8, a 2 px window, 5 steps, full
        // shading, outline 0.55 at 1 px, and a 1.15 colour punch.
        params.p[0][0] = 0.8f;   // flatten
        params.p[0][1] = 2.0f;   // window radius, in pixels
        params.p[0][2] = 5.0f;   // bands
        params.p[0][3] = 1.0f;   // shading
        params.p[1][0] = 0.55f;  // outline
        params.p[1][1] = 1.0f;   // outline width, in pixels
        params.p[1][2] = 1.15f;  // colour punch
    } else if (id == "godrays") {
        params.p[0][0] = 0.5f;   // sun u, from the frame
        params.p[0][1] = 0.5f;   // sun v
        params.p[0][2] = 32.0f;  // taps
        params.p[0][3] = 0.0f;   // visibility
    }
}

void PostChain::set_effects(const std::vector<std::string>& ids) {
    base_ids_ = ids;
    // A run that names the god rays on its command line starts with them on; after this, only
    // the two Sky rows move them.
    if (!effects_started_) {
        effects_started_ = true;
        godrays_on_ = std::find(ids.begin(), ids.end(), "godrays") != ids.end();
    }
    rebuild();
}

void PostChain::set_godrays(bool on) {
    godrays_on_ = on;
    rebuild();
}

void PostChain::set_godrays_quality(int percent) {
    godrays_quality_ = std::clamp(percent, 1, 1000);
    // The pass prints its tap count once; a new quality is a new count worth printing.
    godrays_reported_ = false;
}

void PostChain::rebuild() {
    passes_.clear();
    pass_ids_.clear();
    if (base_ids_.empty() && !godrays_on_) {
        std::printf("[v1] post: no effect, the picture goes straight to the window\n");
        std::fflush(stdout);
        return;
    }
    effects::Registry registry;
    std::string error;
    if (!registry.load_file("data/shaders.json", &error)) {
        std::fprintf(stderr, "post: cannot read data/shaders.json: %s\n", error.c_str());
        return;
    }
    const auto requested = [this](const std::string& id) {
        return std::find(base_ids_.begin(), base_ids_.end(), id) != base_ids_.end();
    };
    for (const effects::Effect& effect : registry.effects()) {
        if (!requested(effect.id)) {
            continue;
        }
        // A camera effect draws nothing: the driver writes its offset into the camera, and a
        // pass for it would look for a shader the registry never names.
        if (!effects::kind_draws(effect.kind)) {
            continue;
        }
        if (effect.id == "blur") {
            // The game's chain: three downsamples at 1, 2 and 4, two upsamples at 4 and 2, then
            // the registry's own pass at 1. Every one is a full-frame pass, which is how the
            // game reproduces a half-resolution pyramid without half-resolution targets.
            for (const float scale : {1.0f, 2.0f, 4.0f}) {
                Pass pass{"blur_downsample", {}, false};
                default_params("blur_downsample", pass.params);
                pass.params.p[0][0] = scale;
                passes_.push_back(pass);
                pass_ids_.push_back("blur_downsample@" + std::to_string(static_cast<int>(scale)));
            }
            for (const float scale : {4.0f, 2.0f}) {
                Pass pass{"blur", {}, false};
                default_params("blur", pass.params);
                pass.params.p[0][0] = scale;
                passes_.push_back(pass);
                pass_ids_.push_back("blur@" + std::to_string(static_cast<int>(scale)));
            }
            Pass last{"blur", {}, false};
            default_params("blur", last.params);
            last.params.p[0][0] = 1.0f;
            passes_.push_back(last);
            pass_ids_.push_back("blur");
            continue;
        }
        Pass pass{effect.id, {}, effect.id == "phosphor"};
        default_params(effect.id, pass.params);
        passes_.push_back(pass);
        pass_ids_.push_back(effect.id);
    }
    // The god rays' driver is not a registry entry -- the game's own `godrays_overlay` is a
    // separate node from `ShaderOverlay` -- so a run may ask for it by name and get the pass.
    if ((godrays_on_ || requested("godrays")) &&
        std::find(pass_ids_.begin(), pass_ids_.end(), "godrays") == pass_ids_.end()) {
        Pass pass{"godrays", {}, false};
        default_params("godrays", pass.params);
        passes_.push_back(pass);
        pass_ids_.push_back("godrays");
    }
    if (passes_.size() > static_cast<size_t>(kMaxPasses)) {
        std::fprintf(stderr, "post: %zu passes is more than the %d the chain holds\n",
                     passes_.size(), kMaxPasses);
        passes_.resize(static_cast<size_t>(kMaxPasses));
        pass_ids_.resize(static_cast<size_t>(kMaxPasses));
    }
    std::printf("[v1] post: %zu passes --", passes_.size());
    for (const std::string& id : pass_ids_) {
        std::printf(" %s", id.c_str());
    }
    std::printf("\n");
    std::fflush(stdout);
}

VkImageView PostChain::run(VkCommandBuffer cmd, const Frame& frame) {
    VkImageView source = context_->scene_color_view();
    if (passes_.empty()) {
        return source;
    }
    const VkDevice device = context_->device();
    const float width = static_cast<float>(frame.extent.width);
    const float height = static_cast<float>(frame.extent.height);
    bool history_written = false;
    int32_t target = 0;

    for (size_t i = 0; i < passes_.size(); ++i) {
        const Pass& pass = passes_[i];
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
        if (pass.shader == "godrays") {
            params.p[0][0] = frame.sun_uv[0];
            params.p[0][1] = frame.sun_uv[1];
            params.p[0][2] =
                static_cast<float>(VoxelEngine::ray_samples(height, godrays_quality_, 0));
            params.p[0][3] = frame.sun_visibility;
            if (!godrays_reported_) {
                godrays_reported_ = true;
                std::printf("[v1] godrays: sun at %.3f,%.3f, visibility %.2f, direction "
                            "%.2f,%.2f,%.2f, %d taps\n",
                            static_cast<double>(frame.sun_uv[0]),
                            static_cast<double>(frame.sun_uv[1]),
                            static_cast<double>(frame.sun_visibility),
                            static_cast<double>(frame.sun_direction[0]),
                            static_cast<double>(frame.sun_direction[1]),
                            static_cast<double>(frame.sun_direction[2]),
                            static_cast<int>(params.p[0][2]));
                std::fflush(stdout);
            }
        }
        set_anime_depth_params(pass.shader == "anime", frame,
                               context_->scene_depth_view() != VK_NULL_HANDLE, params,
                               anime_reported_);
        std::memcpy(params_mapped_[i], &params, sizeof(PostParams));
        vmaFlushAllocation(context_->allocator(), params_allocation_[i], 0, VK_WHOLE_SIZE);

        const VkImageView history = pass.history && history_read_ >= 0
                                        ? history_view_[history_read_]
                                        : blank_view_;
        // The sampler this pass reads through: the game's hint for its shader, not one choice
        // for the chain. `anime` and `grain` are nearest; the rest are linear.
        const VkSampler pass_sampler =
            post_pass_nearest(pass.shader) ? sampler_nearest_ : sampler_;
        const bool has_depth = context_->scene_depth_view() != VK_NULL_HANDLE;
        const VkDescriptorImageInfo image_info[3] = {
            {pass_sampler, source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {pass_sampler, history, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {pass_sampler, has_depth ? context_->scene_depth_view() : blank_view_,
             has_depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
                       : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        };
        VkDescriptorBufferInfo buffer_info{params_buffer_[i], 0, sizeof(PostParams)};
        VkWriteDescriptorSet writes[4]{};
        for (int32_t w = 0; w < 4; ++w) {
            writes[w].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[w].dstSet = pass_set_[i];
            writes[w].dstBinding = static_cast<uint32_t>(w);
            writes[w].descriptorCount = 1;
            if (w == 1) {
                writes[w].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                writes[w].pBufferInfo = &buffer_info;
            } else {
                writes[w].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[w].pImageInfo = &image_info[w == 0 ? 0 : w - 1];
            }
        }
        vkUpdateDescriptorSets(device, 4, writes, 0, nullptr);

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
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1,
                                &pass_set_[i], 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRenderPass(cmd);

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
    if (pipeline == VK_NULL_HANDLE || composite_set_ == VK_NULL_HANDLE) {
        return;
    }
    const VkDescriptorImageInfo image_info[3] = {
        {sampler_, source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {sampler_, blank_view_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {sampler_, blank_view_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    };
    VkDescriptorBufferInfo buffer_info{params_buffer_[0], 0, sizeof(PostParams)};
    VkWriteDescriptorSet writes[4]{};
    for (int32_t w = 0; w < 4; ++w) {
        writes[w].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[w].dstSet = composite_set_;
        writes[w].dstBinding = static_cast<uint32_t>(w);
        writes[w].descriptorCount = 1;
        if (w == 1) {
            writes[w].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            writes[w].pBufferInfo = &buffer_info;
        } else {
            writes[w].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[w].pImageInfo = &image_info[w == 0 ? 0 : w - 1];
        }
    }
    vkUpdateDescriptorSets(context_->device(), 4, writes, 0, nullptr);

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
                            &composite_set_, 0, nullptr);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}

} // namespace detail
} // namespace vk1
