// Re-uploading the texture array in place. See vk_pipeline.hpp.
//
// `/texturepack` has to change the picture in a running world. Recreating the whole array
// would also recreate its descriptor set LAYOUT, and the chunk, water and viewmodel
// pipelines were built against the old one: destroying a layout a live pipeline names is
// undefined behaviour, not a reload. So the layout, the set and the sampler stay, and only
// the two images behind them are replaced -- which is what the set points at.

#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_pipeline.hpp"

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
    // Nothing may still be reading the old images: this is called between frames, but a
    // mailbox present can have one frame in flight.
    vkDeviceWaitIdle(context.device());
    context_ = &context;
    destroy_layer_images();
    if (!build_layer_images(context)) {
        return false;
    }
    const VkDevice device = context.device();
    VkDescriptorImageInfo image_descriptors[2]{};
    image_descriptors[0].sampler = sampler_;
    image_descriptors[0].imageView = view_;
    image_descriptors[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image_descriptors[1].sampler = sampler_;
    image_descriptors[1].imageView = emissive_view_;
    image_descriptors[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet writes[2]{};
    for (int i = 0; i < 2; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set_;
        writes[i].dstBinding = static_cast<uint32_t>(i);
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = &image_descriptors[i];
    }
    vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);
    return true;
}

} // namespace vk1
