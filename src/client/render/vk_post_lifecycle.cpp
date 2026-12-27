#include "src/client/render/vk_post.hpp"

#include "src/client/render/vk_context.hpp"

#include <cstdio>

// -----------------------------------------------------------------------------
// The chain's lifecycle: create, the resize rebuild, and teardown. Split from
// vk_post.cpp at the file-size cap; the frame walk is vk_post.cpp's, the pass
// list is vk_post_effects.cpp's, and the chain's own objects are
// vk_post_setup.cpp's.
// -----------------------------------------------------------------------------

namespace vk1 {
namespace detail {

bool PostChain::create(Context& context, const char* shader_dir, std::string& why) {
    context_ = &context;
    shader_dir_ = shader_dir != nullptr ? shader_dir : "build/vk";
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

void PostChain::ensure_size(VkExtent2D) {
    if (context_ == nullptr) {
        return;
    }
    const VkExtent2D scene = context_->scene_extent();
    if (scene.width == extent_.width && scene.height == extent_.height) {
        return;
    }
    // `begin_frame` has already waited THIS slot's fence, and the other slot's submission
    // precedes this frame's on the same queue: the targets are shared GPU-side resources,
    // so they are rebuilt once for both slots rather than kept per slot.
    destroy_targets();
    extent_ = scene;
    if (!create_targets() || !create_history()) {
        std::fprintf(stderr, "post: targets did not rebuild for %ux%u\n", scene.width,
                     scene.height);
    }
    // Per slot: this slot's params may be rebuilt now (its fence was waited); the other
    // slot's stay untouched -- its submission may still read them, and its sets name the
    // new targets from its own next `run`, which rewrites every binding before it binds.
    const uint32_t slot = context_->frame_slot();
    destroy_slot_params(slot);
    if (!create_slot_params(slot)) {
        std::fprintf(stderr, "post: params buffers did not rebuild for %ux%u\n", scene.width,
                     scene.height);
    }
}

void PostChain::destroy() {
    if (context_ == nullptr) {
        return;
    }
    context_->wait_frame();
    const VkDevice device = context_->device();
    for (Pipeline& pipeline : pipelines_) {
        if (pipeline.pipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(device, pipeline.pipeline, nullptr);
        }
    }
    pipelines_.clear();
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        destroy_slot_params(slot);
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

} // namespace detail
} // namespace vk1
