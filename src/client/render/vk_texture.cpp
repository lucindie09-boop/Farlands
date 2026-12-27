// V1's texture array. Agent C's file; see vk_pipeline.hpp for the contract.
//
// One layer per value a chunk vertex's texture byte can hold, filled with the
// real block art where the block registry names a picture and with the engine's
// magenta/black checker where it does not, so no index can fall off the array and
// a wrong one is loud. Which layer is which picture, and the PNG decode behind
// it, are `vk_texture_sources.hpp`'s job: this file moves bytes to the device and
// nothing else -- and since the Mipmaps and Compression rows, not even that on its
// own: the chain, the BC1 encoding and the upload are `vk_texture_mips.cpp`'s, and the
// sampler and format are built around the same `ArrayFormat`.

#include "src/client/render/vk_pipeline.hpp"

#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_texture_mips.hpp"
#include "src/client/base/vk_texture_sources.hpp"

#include "core/block_types.hpp"
#include "render/liquid_texture.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace vk1 {

namespace {

// One texel grid for every layer and one layer for every value a chunk vertex's
// texture byte can hold: 16 x 16 x 256 x 4 bytes is a quarter of a megabyte, and
// it removes the "which layer is this index" question from V1 entirely.
constexpr uint32_t kLayerSize = 16;
constexpr uint32_t kLayerCount = 256;

// The baked-model array: the models' own 64 px art, one layer per model texture
// name, still one layer per value the material byte can hold.
constexpr uint32_t kModelLayerSize = 64;
constexpr uint32_t kModelLayerCount = 256;

// The world's liquid faces show the generated strip, not the shipped still: the preset's own
// first frame goes into the layer the liquid blocks' faces name (`water`, `lava`, `acid` in
// `data/block_definitions.json`). This is the frame the array starts on; the strip then steps in
// place, one layer at a time, in `vk_liquid_frames.cpp` -- no rebuild, and `/texturepack` still
// builds every layer again.
int32_t replace_liquid_layers(const BlockTextures& textures, uint32_t layer_size,
                              uint32_t layer_count, std::vector<uint8_t>& pixels) {
    int32_t replaced = 0;
    for (const char* name : {"water", "lava", "acid"}) {
        VoxelEngine::liquid::Style style;
        if (!VoxelEngine::liquid::style_from_name(name, style)) continue;

        int32_t layer = -1;
        for (uint32_t i = 0; i < layer_count && i < textures.names.size(); ++i) {
            if (textures.names[i] == name) {
                layer = static_cast<int32_t>(i);
                break;
            }
        }
        // Layer 0 is the array's shared fallback: a block whose face names no picture draws it,
        // so painting it with a liquid's art would repaint every unnamed face.
        if (layer <= 0) continue;
        const VoxelEngine::liquid::Settings settings =
            VoxelEngine::liquid::style_settings(style, layer_size);
        const VoxelEngine::liquid::Strip strip = VoxelEngine::liquid::generate(settings);
        if (strip.width != static_cast<int>(layer_size)) continue;
        const size_t bytes = static_cast<size_t>(layer_size) * layer_size * 4;
        std::memcpy(pixels.data() + static_cast<size_t>(layer) * bytes, strip.frame_data(0),
                    bytes);
        std::printf("[v1] liquid: layer %d for '%s' shows its preset's first frame\n", layer,
                    name);
        ++replaced;
    }
    return replaced;
}

} // namespace

bool TextureArray::build_layer_images(Context& context) {
    const VkDeviceSize layer_bytes =
        static_cast<VkDeviceSize>(kLayerSize) * kLayerSize * 4u;
    const VkDeviceSize image_bytes = layer_bytes * kLayerCount;

    // The pixels: the block art at the layer the mesher's index names, the checker
    // everywhere else. A texture the user moved keeps its checker layer, so the
    // window still comes up and the gap is visible rather than suspected.
    BlockTextures block_textures;
    if (!load_block_textures(kLayerSize, kLayerCount, block_textures)) {
        std::fprintf(stderr, "texture array: no layer pixels could be built\n");
        return false;
    }
    if (block_textures.layers.size() != kLayerCount) {
        std::fprintf(stderr, "texture array: %zu layers for %u expected\n",
                     block_textures.layers.size(), kLayerCount);
        return false;
    }
    std::vector<uint8_t> pixels(image_bytes);
    for (uint32_t layer = 0; layer < kLayerCount; ++layer) {
        const std::vector<uint8_t>& source = block_textures.layers[layer];
        if (source.size() != layer_bytes) {
            std::fprintf(stderr, "texture array: layer %u is %zu bytes, not %llu\n", layer,
                         source.size(), static_cast<unsigned long long>(layer_bytes));
            return false;
        }
        std::memcpy(pixels.data() + layer * layer_bytes, source.data(), layer_bytes);
    }
    std::printf("[v1] textures: %u layers at %u px, %u from assets/textures/blocks, %u keep the "
                "checker; %u blocks named, %u faces left on layer 0\n",
                kLayerCount, block_textures.layer_size, block_textures.real_layers,
                kLayerCount - block_textures.real_layers, block_textures.named_blocks,
                block_textures.unnamed_faces);
    // The liquid layers last, so the shipped `water.png` and `lava.png` are replaced by the
    // generated art in the same array the mesher already points at.
    const int32_t liquid_layers =
        replace_liquid_layers(block_textures, kLayerSize, kLayerCount, pixels);
    std::printf("[v1] liquid: %d layer(s) from their presets\n", static_cast<int>(liquid_layers));
    // The layer the water blocks name, so a surface that does not show the preset is traced to
    // the registry mapping rather than guessed at.
    VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    for (size_t id = 0; id < registry.get_count(); ++id) {
        const VoxelEngine::BlockType* block =
            registry.get_block_mutable(static_cast<VoxelEngine::BlockID>(id));
        if (block == nullptr || block->name == nullptr) continue;
        if (std::strcmp(block->name, "surface_water") != 0 &&
            std::strcmp(block->name, "water") != 0) {
            continue;
        }
        std::printf("[v1] liquid: '%s' draws layers %d %d %d %d %d %d\n", block->name,
                    block->texture_indices[0], block->texture_indices[1],
                    block->texture_indices[2], block->texture_indices[3],
                    block->texture_indices[4], block->texture_indices[5]);
    }

    // The storage format the two settings rows choose, carried through to the sampler so the two
    // cannot describe different arrays.
    ArrayFormat format;
    format.size = kLayerSize;
    format.count = kLayerCount;
    format.compressed = compressed_;
    format.mipmaps = mipmaps_enabled_;
    if (!create_array_image(context, format, pixels, image_, allocation_, view_)) {
        return false;
    }

    // The emissive array, in the same format for the same reason: the terrain shader samples the
    // two arrays through one sampler, and a chain one of them lacks would be a level the other
    // does not have.
    BlockEmissive emissive;
    if (!load_block_emissive_textures(kLayerSize, kLayerCount, emissive)) {
        std::fprintf(stderr, "texture array: no emissive layers could be built\n");
        return false;
    }
    std::vector<uint8_t> emissive_pixels(static_cast<std::size_t>(image_bytes));
    for (uint32_t layer = 0; layer < kLayerCount; ++layer) {
        const std::vector<uint8_t>& source = emissive.layers[layer];
        if (source.size() != layer_bytes) {
            std::fprintf(stderr, "texture array: emissive layer %u is the wrong size\n", layer);
            return false;
        }
        std::memcpy(emissive_pixels.data() + layer * layer_bytes, source.data(), layer_bytes);
    }
    ArrayFormat emissive_format = format;
    if (!create_array_image(context, emissive_format, emissive_pixels, emissive_image_,
                            emissive_allocation_, emissive_view_)) {
        return false;
    }
    std::printf("[v1] emissive: %u glowing layers from assets/textures/blocks, %u faces carry "
                "an index\n",
                emissive.real_layers, emissive.named_faces);

    // The model array, in the same format settings as the block one: a model's
    // UVs address texels of a 64 px atlas, which the 16 px array cannot hold.
    BlockModelTextures model_textures;
    if (!load_block_model_textures(kModelLayerSize, kModelLayerCount, model_textures)) {
        std::fprintf(stderr, "texture array: no model layers could be built\n");
        return false;
    }
    const VkDeviceSize model_layer_bytes =
        static_cast<VkDeviceSize>(kModelLayerSize) * kModelLayerSize * 4u;
    const VkDeviceSize model_image_bytes = model_layer_bytes * kModelLayerCount;
    std::vector<uint8_t> model_pixels(model_image_bytes);
    for (uint32_t layer = 0; layer < kModelLayerCount; ++layer) {
        const std::vector<uint8_t>& source = model_textures.layers[layer];
        if (source.size() != model_layer_bytes) {
            std::fprintf(stderr, "texture array: model layer %u is the wrong size\n", layer);
            return false;
        }
        std::memcpy(model_pixels.data() + layer * model_layer_bytes, source.data(),
                    model_layer_bytes);
    }
    ArrayFormat model_format = format;
    model_format.size = kModelLayerSize;
    model_format.count = kModelLayerCount;
    if (!create_array_image(context, model_format, model_pixels, model_image_,
                            model_allocation_, model_view_)) {
        return false;
    }
    model_levels_ = model_format.levels();

    // What the array actually ended up as: `create_array_image` may have refused BC1 on a device
    // that cannot sample it, and the row's own state follows the image rather than the request.
    format_ = format;
    levels_ = format_.levels();
    compressed_ = format_.compressed;
    return true;
}

bool TextureArray::create(Context& context) {
    context_ = &context;

    if (!build_layer_images(context)) {
        return false;
    }

    // The sampler comes from the two filter rows over the chain that was just built, so an array
    // created after `--set mipmaps_enabled=0` or a compression toggle opens with the row's own
    // answer rather than with the defaults.
    if (!build_sampler(context, true)) {
        return false;
    }

    const VkDevice device = context.device();

    // Three bindings, one sampler: 0 is the albedo array, 1 the emissive one and
    // 2 the baked-model array -- the same trio the terrain shader declares.
    VkDescriptorSetLayoutBinding bindings[3]{};
    for (int i = 0; i < 3; ++i) {
        bindings[i].binding = static_cast<uint32_t>(i);
        bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo set_info{};
    set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set_info.bindingCount = 3;
    set_info.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(device, &set_info, nullptr, &set_layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkCreateDescriptorSetLayout failed\n");
        return false;
    }

    VkDescriptorPoolSize pool_size{};
    pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    pool_size.descriptorCount = 3;
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = 1;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    if (vkCreateDescriptorPool(device, &pool_info, nullptr, &pool_) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkCreateDescriptorPool failed\n");
        return false;
    }

    VkDescriptorSetAllocateInfo set_allocate{};
    set_allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    set_allocate.descriptorPool = pool_;
    set_allocate.descriptorSetCount = 1;
    set_allocate.pSetLayouts = &set_layout_;
    if (vkAllocateDescriptorSets(device, &set_allocate, &set_) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkAllocateDescriptorSets failed\n");
        return false;
    }

    // The set exists now, so the two views and the sampler can be written into it.
    update_descriptor_set();
    return true;
}

void TextureArray::destroy() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    if (pool_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(device, pool_, nullptr);
        pool_ = VK_NULL_HANDLE;
        set_ = VK_NULL_HANDLE;
    }
    if (set_layout_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device, set_layout_, nullptr);
        set_layout_ = VK_NULL_HANDLE;
    }
    if (sampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(device, sampler_, nullptr);
        sampler_ = VK_NULL_HANDLE;
    }
    if (emissive_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, emissive_view_, nullptr);
        emissive_view_ = VK_NULL_HANDLE;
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
    context_ = nullptr;
}

} // namespace vk1
