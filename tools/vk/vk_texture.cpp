// V1's texture array. Agent C's file; see vk_pipeline.hpp for the contract.
//
// One layer per value a chunk vertex's texture byte can hold, filled with the
// real block art where the block registry names a picture and with the engine's
// magenta/black checker where it does not, so no index can fall off the array and
// a wrong one is loud. Which layer is which picture, and the PNG decode behind
// it, are `vk_texture_sources.hpp`'s job: this file moves bytes to the device and
// nothing else.

#include "tools/vk/vk_pipeline.hpp"

#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_texture_sources.hpp"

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

// A graphics queue family. `Context` does not publish the one its queue came
// from, so this picks the first family with the graphics bit -- the one the
// context must have picked too on any single-graphics-family device. More than
// one is reported, because that is the case where the assumption could bite.
uint32_t pick_graphics_family(VkPhysicalDevice physical) {
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families.data());
    uint32_t chosen = UINT32_MAX;
    uint32_t graphics_families = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0u) {
            ++graphics_families;
            if (chosen == UINT32_MAX) chosen = i;
        }
    }
    if (graphics_families > 1) {
        std::fprintf(stderr,
                     "texture array: %u graphics queue families; uploading through family %u\n",
                     graphics_families, chosen);
    }
    return chosen;
}

// Copies the staged bytes into the image and leaves it readable by the shader:
// one submit, waited on, because this runs once at startup.
bool upload_image(VkDevice device, VkQueue queue, VkImage image, VkBuffer staging,
                  uint32_t family) {
    VkCommandPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool_info.queueFamilyIndex = family;
    VkCommandPool pool = VK_NULL_HANDLE;
    if (vkCreateCommandPool(device, &pool_info, nullptr, &pool) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkCreateCommandPool failed\n");
        return false;
    }

    VkCommandBufferAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocate.commandPool = pool;
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(device, &allocate, &cmd) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkAllocateCommandBuffers failed\n");
        vkDestroyCommandPool(device, pool, nullptr);
        return false;
    }

    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &begin);

    VkImageMemoryBarrier to_transfer{};
    to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_transfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_transfer.image = image;
    to_transfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, kLayerCount};
    to_transfer.srcAccessMask = 0;
    to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &to_transfer);

    VkBufferImageCopy region{};
    region.bufferOffset = 0;
    region.bufferRowLength = 0;
    region.bufferImageHeight = 0;
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, kLayerCount};
    region.imageOffset = {0, 0, 0};
    region.imageExtent = {kLayerSize, kLayerSize, 1};
    vkCmdCopyBufferToImage(cmd, staging, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                           &region);

    VkImageMemoryBarrier to_shader = to_transfer;
    to_shader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_shader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    to_shader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    to_shader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &to_shader);
    vkEndCommandBuffer(cmd);

    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    VkFenceCreateInfo fence_info{};
    fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    VkFence fence = VK_NULL_HANDLE;
    vkCreateFence(device, &fence_info, nullptr, &fence);
    const VkResult submitted = vkQueueSubmit(queue, 1, &submit, fence);
    if (submitted == VK_SUCCESS) {
        vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);
    }
    vkDestroyFence(device, fence, nullptr);
    vkDestroyCommandPool(device, pool, nullptr);
    if (submitted != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkQueueSubmit failed (%d)\n",
                     static_cast<int>(submitted));
        return false;
    }
    return true;
}

// One array image, uploaded and left readable: the albedo array and the emissive
// array are the same object with different pixels, so the walk from bytes to a
// sampled `sampler2DArray` is written once.
bool create_array_image(Context& context, uint32_t size, uint32_t count,
                        const std::vector<uint8_t>& pixels, VkImage& image,
                        VmaAllocation& allocation, VkImageView& view) {
    const VkPhysicalDevice physical = context.physical_device();
    const VkDevice device = context.device();
    const VkDeviceSize image_bytes = static_cast<VkDeviceSize>(size) * size * 4u * count;
    if (pixels.size() != static_cast<std::size_t>(image_bytes)) {
        std::fprintf(stderr, "texture array: %zu bytes for an image of %llu\n", pixels.size(),
                     static_cast<unsigned long long>(image_bytes));
        return false;
    }

    VkImageCreateInfo image_info{};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    // sRGB, so a sample is decoded to linear before it is filtered or lit: the game's
    // `source_color`. Without it the scene target encodes the art a second time.
    image_info.format = VK_FORMAT_R8G8B8A8_SRGB;
    image_info.extent = {size, size, 1};
    image_info.mipLevels = 1;
    image_info.arrayLayers = count;
    image_info.samples = VK_SAMPLE_COUNT_1_BIT;
    image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    // One image, one VMA suballocation: an array is a quarter of a megabyte and lives
    // for the whole run, so it is exactly what a pool is for.
    VmaAllocationCreateInfo image_allocation{};
    image_allocation.usage = VMA_MEMORY_USAGE_AUTO;
    if (vmaCreateImage(context.allocator(), &image_info, &image_allocation, &image, &allocation,
                       nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vmaCreateImage failed\n");
        return false;
    }

    // The staging buffer is as large as the whole image: one upload, one copy. VMA
    // picks a host-visible, host-coherent type for it because the flag below says the
    // host writes it sequentially and never reads it back.
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = image_bytes;
    buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkBuffer staging = VK_NULL_HANDLE;
    VmaAllocation staging_allocation = VK_NULL_HANDLE;
    VmaAllocationCreateInfo staging_info{};
    staging_info.usage = VMA_MEMORY_USAGE_AUTO;
    staging_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    bool staged = false;
    if (vmaCreateBuffer(context.allocator(), &buffer_info, &staging_info, &staging,
                        &staging_allocation, nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vmaCreateBuffer (staging) failed\n");
        return false;
    }
    void* mapped = nullptr;
    if (vmaMapMemory(context.allocator(), staging_allocation, &mapped) == VK_SUCCESS) {
        std::memcpy(mapped, pixels.data(), static_cast<std::size_t>(image_bytes));
        vmaUnmapMemory(context.allocator(), staging_allocation);
        staged = true;
    }
    if (!staged) {
        std::fprintf(stderr, "texture array: the staging buffer could not be filled\n");
    } else {
        const uint32_t family = pick_graphics_family(physical);
        if (family == UINT32_MAX || !upload_image(device, context.queue(), image, staging, family)) {
            std::fprintf(stderr, "texture array: the upload failed\n");
            staged = false;
        }
    }
    vmaDestroyBuffer(context.allocator(), staging, staging_allocation);
    if (!staged) {
        return false;
    }

    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    view_info.format = VK_FORMAT_R8G8B8A8_SRGB;
    view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, count};
    if (vkCreateImageView(device, &view_info, nullptr, &view) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkCreateImageView failed\n");
        return false;
    }
    return true;
}

} // namespace

namespace {

// The world's liquid faces show the generated strip, not the shipped still: the preset's own
// first frame goes into the layer the liquid blocks' faces name (`water`, `lava`, `acid` in
// `data/block_definitions.json`). The animation is `render/liquid_animation.hpp`'s rule and is
// played by `--liquid-demo` and the lab; the world's faces hold this frame until the array is
// built again, which is what `/texturepack` does.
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
    // The device is already known: create set it, and reload keeps it.
    const VkDevice device = context.device();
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

    if (!create_array_image(context, kLayerSize, kLayerCount, pixels, image_, allocation_,
                            view_)) {
        return false;
    }

    // The emissive array, uploaded the same way, and reported the same way: a count
    // of the layers that came from disk is how a missing glow texture is noticed.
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
    if (!create_array_image(context, kLayerSize, kLayerCount, emissive_pixels, emissive_image_,
                            emissive_allocation_, emissive_view_)) {
        return false;
    }
    std::printf("[v1] emissive: %u glowing layers from assets/textures/blocks, %u faces carry "
                "an index\n",
                emissive.real_layers, emissive.named_faces);

    return true;
}

bool TextureArray::create(Context& context) {
    context_ = &context;
    const VkPhysicalDevice physical = context.physical_device();
    const VkDevice device = context.device();

    if (!build_layer_images(context)) {
        return false;
    }

    // Nearest filtering and repeat, which is the game's sampler for block textures:
    // `filter_nearest_mipmap` on the terrain, water and LOD arrays (voxel_shader.gdshader:30,
    // voxel_shader_water.gdshader:37, lod_grid.gdshader:43) and `filter_nearest` on an item's
    // albedo. There is one mip level, so `maxLod` 0 makes the mipmap mode unused until a later
    // row adds the chain; it is left LINEAR so that row is a mip build and nothing else.
    // Repeat stays: a block texture is tiled across a face.
    VkSamplerCreateInfo sampler_info{};
    sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler_info.magFilter = VK_FILTER_NEAREST;
    sampler_info.minFilter = VK_FILTER_NEAREST;
    sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler_info.maxLod = 0.0f;
    if (vkCreateSampler(device, &sampler_info, nullptr, &sampler_) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkCreateSampler failed\n");
        return false;
    }
    std::printf("[v1] sampler: blocks mag=nearest min=nearest\n");

    // Two bindings, one sampler: 0 is the albedo array and 1 the emissive one, the
    // same pair the game's terrain shader declares.
    VkDescriptorSetLayoutBinding bindings[2]{};
    for (int i = 0; i < 2; ++i) {
        bindings[i].binding = static_cast<uint32_t>(i);
        bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo set_info{};
    set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set_info.bindingCount = 2;
    set_info.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(device, &set_info, nullptr, &set_layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkCreateDescriptorSetLayout failed\n");
        return false;
    }

    VkDescriptorPoolSize pool_size{};
    pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    pool_size.descriptorCount = 2;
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
