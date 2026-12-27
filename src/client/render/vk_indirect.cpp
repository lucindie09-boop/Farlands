// The indirect draw's GPU objects. See vk_indirect.hpp for the layout contract.
//
// The buffer is host-visible and stays mapped for the life of the device: a
// frame writes its draws straight into it while recording the command buffer,
// flushes once, and the GPU reads the same bytes at submit. That is the same
// trade the staging arena already makes (`vk_render_device_staging.cpp`), and
// for the same reason -- the bytes are written once and never read back.

#include "src/client/render/vk_indirect.hpp"

#include "src/client/render/vk_context.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdio>

namespace vk1 {
namespace {

VkDeviceSize align_up(VkDeviceSize value, VkDeviceSize alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

} // namespace

VkDeviceSize IndirectParams::command_offset(uint32_t pass) const {
    return static_cast<VkDeviceSize>(kPassCount) * kParamCapacity * kParamBytes
           + static_cast<VkDeviceSize>(pass) * kCommandCapacity * kCommandBytes;
}

VkDeviceSize IndirectParams::indexed_command_offset(uint32_t pass) const {
    return static_cast<VkDeviceSize>(kPassCount)
               * (kParamCapacity * kParamBytes + kCommandCapacity * kCommandBytes)
           + static_cast<VkDeviceSize>(pass) * kIndexedCapacity * kIndexedCommandBytes;
}

uint8_t* IndirectParams::params(uint32_t pass) const {
    return static_cast<uint8_t*>(mapped_[slot()])
           + static_cast<std::size_t>(pass) * kParamCapacity * kParamBytes;
}

VkDrawIndirectCommand* IndirectParams::commands(uint32_t pass) const {
    return reinterpret_cast<VkDrawIndirectCommand*>(
        static_cast<uint8_t*>(mapped_[slot()]) + command_offset(pass));
}

VkDrawIndexedIndirectCommand* IndirectParams::indexed_commands(uint32_t pass) const {
    return reinterpret_cast<VkDrawIndexedIndirectCommand*>(
        static_cast<uint8_t*>(mapped_[slot()]) + indexed_command_offset(pass));
}

bool IndirectParams::create(Context& context) {
    context_ = &context;
    const VkDevice device = context.device();

    // The slab array is kSlabCapacity STORAGE_BUFFER descriptors in one set,
    // all visible to the vertex stage -- and Vulkan only guarantees 4 per
    // stage and 8 per set. A device under the shader's maximum gets a smaller
    // array instead of a failed create; binding 0's single buffer comes out
    // of the same two budgets. The shader still declares the maximum: draws
    // only ever index slabs below the synced count, so the unbound tail is
    // unreachable rather than incorrect.
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(context.physical_device(), &properties);
    const VkPhysicalDeviceLimits& limits = properties.limits;
    uint32_t stage_room = limits.maxPerStageDescriptorStorageBuffers;
    uint32_t set_room = limits.maxDescriptorSetStorageBuffers;
    slab_capacity_ = kSlabCapacity;
    if (stage_room > 0) {
        slab_capacity_ = std::min(slab_capacity_, stage_room - 1u);
    }
    if (set_room > 0) {
        slab_capacity_ = std::min(slab_capacity_, set_room - 1u);
    }
    if (slab_capacity_ == 0) {
        std::fprintf(stderr,
                     "vulkan_v1: the device allows no slab storage buffers "
                     "(per-stage %u, per-set %u)\n",
                     limits.maxPerStageDescriptorStorageBuffers,
                     limits.maxDescriptorSetStorageBuffers);
        return false;
    }
    if (slab_capacity_ < kSlabCapacity) {
        std::fprintf(stderr,
                     "vulkan_v1: slab capacity clamped to %u by descriptor limits\n",
                     slab_capacity_);
    }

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
    bindings[1].descriptorCount = slab_capacity_;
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

    // One set per (slot, pass): the pool and the allocation count both scale by
    // the frame slots, and the flat `sets_` array is handed over whole.
    VkDescriptorPoolSize sizes[2]{};
    sizes[0].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    sizes[0].descriptorCount = kPassCount * Context::kFrameSlots;
    sizes[1].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    sizes[1].descriptorCount =
        kPassCount * Context::kFrameSlots * slab_capacity_;
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = kPassCount * Context::kFrameSlots;
    pool_info.poolSizeCount = 2;
    pool_info.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(device, &pool_info, nullptr, &pool_) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: indirect params pool failed\n");
        return false;
    }

    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = pool_;
    allocate.descriptorSetCount = kPassCount * Context::kFrameSlots;
    // vkAllocateDescriptorSets takes an array of layouts; the same layout object
    // repeated is how the sets share one shape. `sets_` is a contiguous
    // [slot][pass] array, so its first element is the whole output array.
    VkDescriptorSetLayout layouts[kPassCount * Context::kFrameSlots];
    for (uint32_t i = 0; i < kPassCount * Context::kFrameSlots; ++i) {
        layouts[i] = set_layout_;
    }
    allocate.pSetLayouts = layouts;
    if (vkAllocateDescriptorSets(device, &allocate, &sets_[0][0]) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: indirect params sets failed\n");
        return false;
    }

    // One mapped buffer a slot: the frame being recorded owns `frame_slot()`'s
    // copy while the other slot's may still be in flight on the GPU.
    const VkDeviceSize params_bytes =
        static_cast<VkDeviceSize>(kPassCount) * kParamCapacity * kParamBytes;
    const VkDeviceSize command_bytes =
        static_cast<VkDeviceSize>(kPassCount) * kCommandCapacity * kCommandBytes
        + static_cast<VkDeviceSize>(kPassCount) * kIndexedCapacity * kIndexedCommandBytes;
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = align_up(params_bytes + command_bytes, 256);
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        if (vmaCreateBuffer(context.allocator(), &buffer_info, &allocation_info,
                            &buffer_[slot], &allocation_[slot], nullptr)
                != VK_SUCCESS) {
            std::fprintf(stderr, "vulkan_v1: the indirect draw buffer failed\n");
            return false;
        }
        if (vmaMapMemory(context.allocator(), allocation_[slot], &mapped_[slot])
                != VK_SUCCESS
            || mapped_[slot] == nullptr) {
            std::fprintf(stderr, "vulkan_v1: the indirect draw buffer would not map\n");
            return false;
        }
    }

    // One write per (slot, pass) set, each naming its own slot's parameter
    // region of that slot's buffer.
    constexpr uint32_t kSetCount = kPassCount * Context::kFrameSlots;
    VkDescriptorBufferInfo regions[kSetCount]{};
    VkWriteDescriptorSet writes[kSetCount]{};
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        for (uint32_t pass = 0; pass < kPassCount; ++pass) {
            const uint32_t set = slot * kPassCount + pass;
            regions[set].buffer = buffer_[slot];
            regions[set].offset =
                static_cast<VkDeviceSize>(pass) * kParamCapacity * kParamBytes;
            regions[set].range = static_cast<VkDeviceSize>(kParamCapacity) * kParamBytes;
            writes[set].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[set].dstSet = sets_[slot][pass];
            writes[set].dstBinding = 0;
            writes[set].descriptorCount = 1;
            writes[set].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[set].pBufferInfo = &regions[set];
        }
    }
    vkUpdateDescriptorSets(device, kSetCount, writes, 0, nullptr);
    // Binding 1 starts empty; the device fills it with the slab list on the
    // first flush (`sync_slabs`).
    return true;
}

void IndirectParams::sync_slabs(const VkBuffer* slabs, uint32_t count) {
    if (context_ == nullptr || slabs == nullptr || count > slab_capacity_) {
        return;
    }
    for (uint32_t i = 0; i < count; ++i) {
        slab_buffers_[i] = slabs[i];
    }
    slab_count_ = count;
    slabs_valid_ = true;
    // The list changed, so EVERY slot's binding 1 is stale: mark them all, then
    // write the current slot now (this call runs inside the frame window, after
    // that slot's fence wait). The others are rewritten lazily at bind time --
    // their submissions may still be in flight.
    for (uint32_t s = 0; s < Context::kFrameSlots; ++s) {
        slab_dirty_[s] = true;
    }
    write_slot_slabs(slot());
}

void IndirectParams::write_slot_slabs(uint32_t slot) {
    if (context_ == nullptr || !slabs_valid_ || !slab_dirty_[slot]
        || buffer_[slot] == VK_NULL_HANDLE) {
        return;
    }
    const VkDevice device = context_->device();
    VkDescriptorBufferInfo infos[kSlabCapacity]{};
    for (uint32_t i = 0; i < slab_capacity_; ++i) {
        infos[i].buffer = i < slab_count_ ? slab_buffers_[i] : buffer_[slot];
        infos[i].offset = 0;
        infos[i].range = VK_WHOLE_SIZE;
    }
    VkWriteDescriptorSet writes[kPassCount]{};
    for (uint32_t pass = 0; pass < kPassCount; ++pass) {
        writes[pass].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[pass].dstSet = sets_[slot][pass];
        writes[pass].dstBinding = 1;
        writes[pass].descriptorCount = slab_capacity_;
        writes[pass].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[pass].pBufferInfo = infos;
    }
    vkUpdateDescriptorSets(device, kPassCount, writes, 0, nullptr);
    slab_dirty_[slot] = false;
}

void IndirectParams::destroy() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        if (mapped_[slot] != nullptr && allocation_[slot] != VK_NULL_HANDLE) {
            vmaUnmapMemory(context_->allocator(), allocation_[slot]);
            mapped_[slot] = nullptr;
        }
        if (buffer_[slot] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), buffer_[slot], allocation_[slot]);
            buffer_[slot] = VK_NULL_HANDLE;
            allocation_[slot] = VK_NULL_HANDLE;
        }
    }
    if (pool_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(device, pool_, nullptr);
        pool_ = VK_NULL_HANDLE;
    }
    if (set_layout_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device, set_layout_, nullptr);
        set_layout_ = VK_NULL_HANDLE;
    }
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        sets_[slot][0] = sets_[slot][1] = VK_NULL_HANDLE;
    }
    context_ = nullptr;
}

} // namespace vk1
