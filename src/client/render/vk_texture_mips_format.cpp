// The Render page's three block-texture rows, on the array that holds them: the mip chain's
// filter and bias (Mipmaps, Mipmap Bias) and the storage format (Compression). See
// vk_pipeline.hpp for the settings-row contract and vk_texture_mips.hpp for the format.
//
// One rule holds this file together: the sampler and the image must describe the SAME format.
// That is why every entry point ends in `build_sampler`, and why the bias cannot outrun the chain
// it biases -- a `maxLod` past the last level samples a level the image does not have, which a
// driver answers with black.

#include "src/client/render/vk_pipeline.hpp"

#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_texture_mips.hpp"
#include "src/client/render/vk_texture_mips_internal.hpp"

#include <algorithm>
#include <cstdio>

namespace vk1 {

bool TextureArray::build_sampler(Context& context, bool announce) {
    // A sampler a recorded frame still names cannot be destroyed under it: reload and the
    // settings rows both run between frames, and the frame fence says when that frame is done.
    if (sampler_ != VK_NULL_HANDLE) {
        context.wait_frame();
        vkDestroySampler(context.device(), sampler_, nullptr);
        sampler_ = VK_NULL_HANDLE;
    }

    // The bias is a sampler parameter here (`mipLodBias`), where the game's shaders pass it to
    // `texture()`: the same LOD nudge, on the sampler that every array-reading shader shares, so
    // a row set once applies to the terrain, the water and the far field together.
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(context.physical_device(), &properties);
    const float max_bias = properties.limits.maxSamplerLodBias;
    const float bias = std::clamp(mipmap_bias_, -max_bias, max_bias);
    // The sampler is shared by all three arrays, so its last level is the deepest
    // chain any of them has: the 64 px model array's chain is longer than the
    // block array's, and a maxLod that stopped short would strand its mips.
    const uint32_t deepest = std::max(levels_, model_levels_);
    const float last_level =
        static_cast<float>(deepest > 1 ? deepest - 1 : 0);

    // Whether the format can be filtered linearly decides the mipmap mode: a block-compressed
    // format on a device without the feature is sampled nearest, which is a harder switch between
    // levels but never an invalid sampler.
    VkFormatProperties format_properties{};
    vkGetPhysicalDeviceFormatProperties(context.physical_device(), format_.format(),
                                       &format_properties);
    const bool filterable =
        (format_properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)
        != 0;

    // Nearest filtering and repeat, the sampler block textures take: nearest on
    // the terrain and water arrays and on an item's albedo. Repeat stays: a block
    // texture is tiled across a face.
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter = VK_FILTER_NEAREST;
    info.minFilter = VK_FILTER_NEAREST;
    info.mipmapMode = filterable ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    info.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    info.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    info.mipLodBias = mipmaps_enabled_ ? bias : 0.0f;
    info.maxLod = mipmaps_enabled_ ? last_level : 0.0f;
    if (vkCreateSampler(context.device(), &info, nullptr, &sampler_) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkCreateSampler failed\n");
        sampler_ = VK_NULL_HANDLE;
        return false;
    }
    // Both bindings name the sampler, so a new one has to be written into the set that holds the
    // two array views -- before that set exists (`create` builds it after this call) there is
    // nothing to update.
    update_descriptor_set();
    if (announce) {
        std::printf("[v1] mipmaps: %s, bias %.2f (chain %u levels)\n",
                    mipmaps_enabled_ ? "on" : "off", static_cast<double>(mipmaps_enabled_ ? bias : 0.0f),
                    levels_);
        std::fflush(stdout);
    }
    return true;
}

void TextureArray::update_descriptor_set() {
    if (set_ == VK_NULL_HANDLE || sampler_ == VK_NULL_HANDLE || context_ == nullptr) return;
    VkDescriptorImageInfo image_descriptors[3]{};
    image_descriptors[0].sampler = sampler_;
    image_descriptors[0].imageView = view_;
    image_descriptors[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image_descriptors[1].sampler = sampler_;
    image_descriptors[1].imageView = emissive_view_;
    image_descriptors[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image_descriptors[2].sampler = sampler_;
    image_descriptors[2].imageView = model_view_;
    image_descriptors[2].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet writes[3]{};
    for (int i = 0; i < 3; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set_;
        writes[i].dstBinding = static_cast<uint32_t>(i);
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = &image_descriptors[i];
    }
    vkUpdateDescriptorSets(context_->device(), 3, writes, 0, nullptr);
}

bool TextureArray::set_mip_filter(bool enabled, float bias) {
    mipmaps_enabled_ = enabled;
    mipmap_bias_ = bias;
    if (context_ == nullptr || sampler_ == VK_NULL_HANDLE) {
        // Before the array exists there is nothing to filter: the values are kept, and `create`
        // builds the sampler from them, so a row set at startup is the array the run opens.
        std::printf("[v1] mipmaps: %s, bias %.2f (no array yet)\n", enabled ? "on" : "off",
                    static_cast<double>(bias));
        std::fflush(stdout);
        return false;
    }
    return build_sampler(*context_, true);
}

float TextureArray::mip_levels() const { return static_cast<float>(levels_); }

bool TextureArray::set_compressed(bool enabled) {
    if (context_ == nullptr || image_ == VK_NULL_HANDLE) {
        std::printf("[v1] compression: %s (no array yet)\n", enabled ? "on" : "off");
        std::fflush(stdout);
        return false;
    }
    if (compressed_ != enabled) {
        const bool was = compressed_;
        compressed_ = enabled;
        // The format is the image's, not the sampler's, so the array is built again from the
        // texture sources: `reload` is that path already (it keeps the layout, the set and the
        // pipelines built against them, which a rebuild of the whole object would not).
        if (!reload(*context_)) {
            compressed_ = was;
            std::printf("[v1] compression: %s failed, the array stays\n", enabled ? "on" : "off");
            std::fflush(stdout);
            return false;
        }
        // The chain is shorter in BC1 (3 levels of a 16 px layer against 5), so the sampler's
        // last level has to move with it.
        build_sampler(*context_, false);
    }
    std::printf("[v1] compression: %s (%s, %u levels)\n", format_.compressed ? "on" : "off",
                format_.compressed ? "BC1" : "RGBA8", levels_);
    std::fflush(stdout);
    return true;
}

bool TextureArray::write_layer(Context& context, int32_t layer, const uint8_t* rgba) {
    if (image_ == VK_NULL_HANDLE || rgba == nullptr || layer < 0 ||
        static_cast<uint32_t>(layer) >= format_.count) {
        return false;
    }
    const uint32_t levels = format_.levels();
    std::vector<uint8_t> bytes;
    std::vector<VkBufferImageCopy> regions;
    std::vector<uint8_t> level_bytes;
    for (uint32_t level = 0; level < levels; ++level) {
        if (!texture_mips::layer_level_bytes(rgba, format_, level, level_bytes)) return false;
        const uint32_t level_size = std::max(1u, format_.size >> level);
        VkBufferImageCopy region{};
        region.bufferOffset = static_cast<VkDeviceSize>(bytes.size());
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, static_cast<uint32_t>(layer),
                                   1};
        region.imageOffset = {0, 0, 0};
        region.imageExtent = {level_size, level_size, 1};
        regions.push_back(region);
        bytes.insert(bytes.end(), level_bytes.begin(), level_bytes.end());
    }
    return texture_mips::upload_array_copies(context, image_, static_cast<uint32_t>(layer), 1,
                                             levels, bytes, regions);
}

} // namespace vk1
