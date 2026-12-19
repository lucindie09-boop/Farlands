// The indirect draw's GPU objects. See vk_indirect.hpp for the layout contract.
//
// The buffer is host-visible and stays mapped for the life of the device: a
// frame writes its draws straight into it while recording the command buffer,
// flushes once, and the GPU reads the same bytes at submit. That is the same
// trade the staging arena already makes (`vk_render_device_staging.cpp`), and
// for the same reason -- the bytes are written once and never read back.

#include "tools/vk/vk_indirect.hpp"

#include "tools/vk/vk_context.hpp"

#include <cstdio>

namespace vk1 {
namespace {

VkDeviceSize align_up(VkDeviceSize value, VkDeviceSize alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

} // namespace

VkDeviceSize IndirectParams::command_offset(uint32_t pass) const {
    return static_cast<VkDeviceSize>(kPassCount) * kCapacity * kParamBytes
           + static_cast<VkDeviceSize>(pass) * kCapacity * kCommandBytes;
}

VkDeviceSize IndirectParams::indexed_command_offset(uint32_t pass) const {
    return static_cast<VkDeviceSize>(kPassCount) * kCapacity
               * (kParamBytes + kCommandBytes)
           + static_cast<VkDeviceSize>(pass) * kCapacity * kIndexedCommandBytes;
}

uint8_t* IndirectParams::params(uint32_t pass) const {
    return static_cast<uint8_t*>(mapped_)
           + static_cast<VkDeviceSize>(pass) * kCapacity * kParamBytes;
}

VkDrawIndirectCommand* IndirectParams::commands(uint32_t pass) const {
    return reinterpret_cast<VkDrawIndirectCommand*>(
        static_cast<uint8_t*>(mapped_) + command_offset(pass));
}

VkDrawIndexedIndirectCommand* IndirectParams::indexed_commands(uint32_t pass) const {
    return reinterpret_cast<VkDrawIndexedIndirectCommand*>(
        static_cast<uint8_t*>(mapped_) + indexed_command_offset(pass));
}

bool IndirectParams::create(Context& context) {
    context_ = &context;
    const VkDevice device = context.device();

    // Set 2: binding 0 is the per-draw parameter block and binding 1 is the
    // slab array the vertex stage indexes by each draw's slab id. Both are read
    // by the vertex stage only -- the fragment stage never learns which draw a
    // vertex came from.
    VkDescriptorSetLayoutBinding bindings[2]{};
    bindings[0].binding = 0;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[0].descriptorCount = 1;
    bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    bindings[1].binding = 1;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[1].descriptorCount = kSlabCapacity;
    bindings[1].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    VkDescriptorSetLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout_info.bindingCount = 2;
    layout_info.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(device, &layout_info, nullptr, &set_layout_)
        != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: indirect params set layout failed\n");
        return false;
    }

    VkDescriptorPoolSize sizes[2]{};
    sizes[0].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    sizes[0].descriptorCount = kPassCount;
    sizes[1].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    sizes[1].descriptorCount = kPassCount * kSlabCapacity;
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = kPassCount;
    pool_info.poolSizeCount = 2;
    pool_info.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(device, &pool_info, nullptr, &pool_) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: indirect params pool failed\n");
        return false;
    }

    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = pool_;
    allocate.descriptorSetCount = kPassCount;
    // vkAllocateDescriptorSets takes an array of layouts; the same layout object
    // repeated is how two sets share one shape.
    VkDescriptorSetLayout layouts[kPassCount] = {set_layout_, set_layout_};
    allocate.pSetLayouts = layouts;
    if (vkAllocateDescriptorSets(device, &allocate, sets_) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: indirect params sets failed\n");
        return false;
    }

    const VkDeviceSize params_bytes =
        static_cast<VkDeviceSize>(kPassCount) * kCapacity * kParamBytes;
    const VkDeviceSize command_bytes = static_cast<VkDeviceSize>(kPassCount) * kCapacity
                                       * (kCommandBytes + kIndexedCommandBytes);
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = align_up(params_bytes + command_bytes, 256);
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    if (vmaCreateBuffer(context.allocator(), &buffer_info, &allocation_info, &buffer_,
                        &allocation_, nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: the indirect draw buffer failed\n");
        return false;
    }
    if (vmaMapMemory(context.allocator(), allocation_, &mapped_) != VK_SUCCESS
        || mapped_ == nullptr) {
        std::fprintf(stderr, "vulkan_v1: the indirect draw buffer would not map\n");
        return false;
    }

    // One write per set, each naming its own parameter region of the same buffer.
    VkDescriptorBufferInfo regions[kPassCount]{};
    VkWriteDescriptorSet writes[kPassCount]{};
    for (uint32_t pass = 0; pass < kPassCount; ++pass) {
        regions[pass].buffer = buffer_;
        regions[pass].offset = static_cast<VkDeviceSize>(pass) * kCapacity * kParamBytes;
        regions[pass].range = static_cast<VkDeviceSize>(kCapacity) * kParamBytes;
        writes[pass].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[pass].dstSet = sets_[pass];
        writes[pass].dstBinding = 0;
        writes[pass].descriptorCount = 1;
        writes[pass].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[pass].pBufferInfo = &regions[pass];
    }
    vkUpdateDescriptorSets(device, kPassCount, writes, 0, nullptr);
    // Binding 1 starts empty; the device fills it with the slab list on the
    // first flush (`sync_slabs`).
    return true;
}

void IndirectParams::sync_slabs(const VkBuffer* slabs, uint32_t count, VkBuffer fallback) {
    if (context_ == nullptr || slabs == nullptr || count > kSlabCapacity) {
        return;
    }
    const VkDevice device = context_->device();
    VkDescriptorBufferInfo infos[kSlabCapacity]{};
    for (uint32_t i = 0; i < kSlabCapacity; ++i) {
        infos[i].buffer = i < count ? slabs[i] : fallback;
        infos[i].offset = 0;
        infos[i].range = VK_WHOLE_SIZE;
    }
    VkWriteDescriptorSet writes[kPassCount]{};
    for (uint32_t pass = 0; pass < kPassCount; ++pass) {
        writes[pass].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[pass].dstSet = sets_[pass];
        writes[pass].dstBinding = 1;
        writes[pass].descriptorCount = kSlabCapacity;
        writes[pass].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[pass].pBufferInfo = infos;
    }
    vkUpdateDescriptorSets(device, kPassCount, writes, 0, nullptr);
}

void IndirectParams::destroy() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    if (mapped_ != nullptr && allocation_ != VK_NULL_HANDLE) {
        vmaUnmapMemory(context_->allocator(), allocation_);
        mapped_ = nullptr;
    }
    if (buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context_->allocator(), buffer_, allocation_);
        buffer_ = VK_NULL_HANDLE;
        allocation_ = VK_NULL_HANDLE;
    }
    if (pool_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(device, pool_, nullptr);
        pool_ = VK_NULL_HANDLE;
    }
    if (set_layout_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device, set_layout_, nullptr);
        set_layout_ = VK_NULL_HANDLE;
    }
    sets_[0] = sets_[1] = VK_NULL_HANDLE;
    context_ = nullptr;
}

} // namespace vk1
