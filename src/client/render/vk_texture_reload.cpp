// Re-uploading the texture array in place. See vk_pipeline.hpp.
//
// `/texturepack` has to change the picture in a running world. Recreating the whole array
// would also recreate its descriptor set LAYOUT, and the chunk, water and viewmodel
// pipelines were built against the old one: destroying a layout a live pipeline names is
// undefined behaviour, not a reload. So the layout, the set and the sampler stay, and only
// the two images behind them are replaced -- which is what the set points at.

#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_pipeline.hpp"

#include <cstdio>

namespace vk1 {

void TextureArray::destroy_layer_images() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    if (emissive_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, emissive_view_, nullptr);
        emissive_view_ = VK_NULL_HANDLE;
    }
    if (emissive_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), emissive_image_, emissive_allocation_);
        emissive_image_ = VK_NULL_HANDLE;
        emissive_allocation_ = VK_NULL_HANDLE;
    }
    if (model_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, model_view_, nullptr);
        model_view_ = VK_NULL_HANDLE;
    }
    if (model_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), model_image_, model_allocation_);
        model_image_ = VK_NULL_HANDLE;
        model_allocation_ = VK_NULL_HANDLE;
    }
    if (view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, view_, nullptr);
        view_ = VK_NULL_HANDLE;
    }
    if (image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), image_, allocation_);
        image_ = VK_NULL_HANDLE;
        allocation_ = VK_NULL_HANDLE;
    }
}

bool TextureArray::reload(Context& context) {
    if (set_ == VK_NULL_HANDLE || sampler_ == VK_NULL_HANDLE) {
        return false;
    }
    // Nothing may still be reading the old images: this runs between frames, and the frame
    // fence says when the frame that might have sampled them has completed.
    context.wait_frame();
    context_ = &context;
    destroy_layer_images();
    if (!build_layer_images(context)) {
        return false;
    }
    // The set names the two views and the sampler, and `build_layer_images` just replaced one of
    // each: the same write the sampler's own rebuild does (`vk_texture_mips_format.cpp`).
    update_descriptor_set();
    return true;
}

} // namespace vk1
