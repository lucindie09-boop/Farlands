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

uint32_t find_memory_type(const VkPhysicalDeviceMemoryProperties& memory, uint32_t type_bits,
                          VkMemoryPropertyFlags wanted) {
    for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
        if ((type_bits & (1u << i)) != 0u
            && (memory.memoryTypes[i].propertyFlags & wanted) == wanted) {
            return i;
        }
    }
    return UINT32_MAX;
}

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

} // namespace

bool TextureArray::create(Context& context) {
    context_ = &context;
    const VkPhysicalDevice physical = context.physical_device();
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

    VkImageCreateInfo image_info{};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    image_info.format = VK_FORMAT_R8G8B8A8_UNORM;
    image_info.extent = {kLayerSize, kLayerSize, 1};
    image_info.mipLevels = 1;
    image_info.arrayLayers = kLayerCount;
    image_info.samples = VK_SAMPLE_COUNT_1_BIT;
    image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(device, &image_info, nullptr, &image_) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkCreateImage failed\n");
        return false;
    }

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device, image_, &requirements);
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(physical, &memory);
    const uint32_t image_type =
        find_memory_type(memory, requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (image_type == UINT32_MAX) {
        std::fprintf(stderr, "texture array: no device-local memory for the image\n");
        return false;
    }
    VkMemoryAllocateInfo allocate_image{};
    allocate_image.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocate_image.allocationSize = requirements.size;
    allocate_image.memoryTypeIndex = image_type;
    if (vkAllocateMemory(device, &allocate_image, nullptr, &memory_) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkAllocateMemory (image) failed\n");
        return false;
    }
    vkBindImageMemory(device, image_, memory_, 0);

    // The staging buffer is as large as the whole image: one upload, one copy.
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = image_bytes;
    buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkBuffer staging = VK_NULL_HANDLE;
    if (vkCreateBuffer(device, &buffer_info, nullptr, &staging) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkCreateBuffer (staging) failed\n");
        return false;
    }
    VkMemoryRequirements buffer_requirements{};
    vkGetBufferMemoryRequirements(device, staging, &buffer_requirements);
    const uint32_t buffer_type = find_memory_type(memory, buffer_requirements.memoryTypeBits,
                                                  VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
                                                      | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkDeviceMemory staging_memory = VK_NULL_HANDLE;
    bool staged = false;
    if (buffer_type != UINT32_MAX) {
        VkMemoryAllocateInfo allocate_buffer{};
        allocate_buffer.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocate_buffer.allocationSize = buffer_requirements.size;
        allocate_buffer.memoryTypeIndex = buffer_type;
        if (vkAllocateMemory(device, &allocate_buffer, nullptr, &staging_memory) == VK_SUCCESS) {
            vkBindBufferMemory(device, staging, staging_memory, 0);
            void* mapped = nullptr;
            if (vkMapMemory(device, staging_memory, 0, image_bytes, 0, &mapped) == VK_SUCCESS) {
                std::memcpy(mapped, pixels.data(), static_cast<std::size_t>(image_bytes));
                vkUnmapMemory(device, staging_memory);
                staged = true;
            }
        }
    }
    if (!staged) {
        std::fprintf(stderr, "texture array: the staging buffer could not be filled\n");
    } else {
        const uint32_t family = pick_graphics_family(physical);
        if (family == UINT32_MAX
            || !upload_image(device, context.queue(), image_, staging, family)) {
            std::fprintf(stderr, "texture array: the upload failed\n");
            staged = false;
        }
    }
    vkDestroyBuffer(device, staging, nullptr);
    if (staging_memory != VK_NULL_HANDLE) {
        vkFreeMemory(device, staging_memory, nullptr);
    }
    if (!staged) {
        return false;
    }

    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = image_;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    view_info.format = VK_FORMAT_R8G8B8A8_UNORM;
    view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, kLayerCount};
    if (vkCreateImageView(device, &view_info, nullptr, &view_) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkCreateImageView failed\n");
        return false;
    }

    // Linear filtering and repeat: a block texture is tiled across a face, and the
    // checker's squares are what makes a wrong uv visible at a glance.
    VkSamplerCreateInfo sampler_info{};
    sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler_info.magFilter = VK_FILTER_LINEAR;
    sampler_info.minFilter = VK_FILTER_LINEAR;
    sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler_info.maxLod = 0.0f;
    if (vkCreateSampler(device, &sampler_info, nullptr, &sampler_) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkCreateSampler failed\n");
        return false;
    }

    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo set_info{};
    set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set_info.bindingCount = 1;
    set_info.pBindings = &binding;
    if (vkCreateDescriptorSetLayout(device, &set_info, nullptr, &set_layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "texture array: vkCreateDescriptorSetLayout failed\n");
        return false;
    }

    VkDescriptorPoolSize pool_size{};
    pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    pool_size.descriptorCount = 1;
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

    VkDescriptorImageInfo image_descriptor{};
    image_descriptor.sampler = sampler_;
    image_descriptor.imageView = view_;
    image_descriptor.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set_;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image_descriptor;
    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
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
    if (view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, view_, nullptr);
        view_ = VK_NULL_HANDLE;
    }
    if (image_ != VK_NULL_HANDLE) {
        vkDestroyImage(device, image_, nullptr);
        image_ = VK_NULL_HANDLE;
    }
    if (memory_ != VK_NULL_HANDLE) {
        vkFreeMemory(device, memory_, nullptr);
        memory_ = VK_NULL_HANDLE;
    }
    context_ = nullptr;
}

} // namespace vk1
