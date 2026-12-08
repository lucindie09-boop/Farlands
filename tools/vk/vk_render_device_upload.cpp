// The upload half of the Vulkan render device: surfaces moved to the GPU in one batch.
//
// `add_surface` is called on the frame thread outside a frame, and the V1 driver's
// region pass calls it once per surface -- 182 times in a row for a 16-column region.
// The first version of this file staged, submitted and waited per surface, which mea-
// sured 205 ms for those 182 at about 1.1 ms each. Almost none of that is the bytes: a
// surface here is tens of kilobytes, and 1.1 ms is what a queue round trip costs.
//
// So a surface is now staged rather than uploaded: its device-local buffer is created
// (an allocation, no GPU work) and its packed bytes are appended to one growing host
// buffer. `flush_uploads` moves the whole batch with ONE staging buffer, ONE command
// buffer recording every copy, ONE submit and ONE wait. The per-surface `VkBuffer`
// stays, because the draw path binds one buffer per surface with the four streams at
// offsets inside it -- sub-allocating one big buffer would be smaller still and would
// reach into vk_render_device_draw.cpp, which is not this file's to change.
//
// Two consequences worth knowing before editing this:
//   - `render::RenderDevice` has no flush of its own, so the batch is drained by
//     `flush()` (one call in vk_render_device_draw.cpp) before it records a draw. A
//     surface staged and then never flushed has bytes on no device.
//   - a mesh cleared between staging and flushing destroys its buffers, so
//     `destroy_surface` drops that buffer's pending copies. Without that, the copy
//     would name a buffer that no longer exists.
//
// ONE ASSUMPTION, unchanged from the per-surface version: the queue `Context::queue()`
// returns is the device's graphics queue, i.e. the first family advertising graphics.
// The command pool is created on that family, and a pool may only submit its buffers
// to a queue from the same family. V1 creates one queue for graphics and presentation,
// so there is exactly one family this can be; if the context gains a queue of its own
// choosing, the fix is one accessor (`queue_family()` in vk_context.hpp) and
// upload_queue_family() becomes a call to it.

#include "tools/vk/vk_render_device.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace vk1 {
namespace {

// The pipeline's vertex input state is frozen to the chunk layout, so only that
// layout can be drawn. Checking it here rather than at draw time means an
// unsupported surface is refused once, with a count the driver can print, instead
// of being recorded into a frame and rendering garbage.
bool is_chunk_layout(const render::SurfaceView& view) {
    if (view.streams == nullptr || view.stream_count != render::kChunkStreamCount) {
        return false;
    }
    for (uint32_t i = 0; i < render::kChunkStreamCount; ++i) {
        const render::VertexStream& stream = view.streams[i];
        if (stream.data == nullptr || stream.count == 0) {
            return false;
        }
        if (stream.count != view.streams[0].count) {
            return false;  // the streams are one vertex each, in parallel arrays
        }
        if (stream.stride != render::kChunkStreamStrides[i]
            || stream.format != render::kChunkStreamFormats[i]
            || stream.usage != render::kChunkStreamUsages[i]) {
            return false;
        }
    }
    if (view.index_bytes != nullptr && view.index_count == 0) {
        return false;
    }
    return true;
}

uint64_t align_to(uint64_t value, uint64_t alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

} // namespace

uint32_t VulkanRenderDevice::memory_type(uint32_t type_bits,
                                         VkMemoryPropertyFlags wanted) const {
    VkPhysicalDeviceMemoryProperties properties{};
    vkGetPhysicalDeviceMemoryProperties(context_->physical_device(), &properties);
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        if ((type_bits & (1u << i)) == 0) {
            continue;
        }
        if ((properties.memoryTypes[i].propertyFlags & wanted) == wanted) {
            return i;
        }
    }
    return UINT32_MAX;
}

uint32_t VulkanRenderDevice::upload_queue_family() const {
    // See the file comment: the context's queue is the graphics one.
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(context_->physical_device(), &count, nullptr);
    if (count == 0) {
        return UINT32_MAX;
    }
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(context_->physical_device(), &count,
                                             families.data());
    for (uint32_t i = 0; i < count; ++i) {
        if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
            return i;
        }
    }
    return UINT32_MAX;
}

bool VulkanRenderDevice::create_buffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                       VkMemoryPropertyFlags wanted, VkBuffer& buffer,
                                       VkDeviceMemory& memory) const {
    VkDevice device = context_->device();
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = size;
    buffer_info.usage = usage;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(device, &buffer_info, nullptr, &buffer) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: vkCreateBuffer(%llu) failed\n",
                     static_cast<unsigned long long>(size));
        buffer = VK_NULL_HANDLE;
        return false;
    }
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device, buffer, &requirements);
    // Chosen from THIS buffer's allowed types, not from the device's whole table:
    // a buffer may only live in a subset of the memory types, and asking for one
    // outside that subset is a validation error rather than a fallback.
    const uint32_t type_index = memory_type(requirements.memoryTypeBits, wanted);
    if (type_index == UINT32_MAX) {
        std::fprintf(stderr, "vulkan_v1: no memory type for a %llu byte buffer\n",
                     static_cast<unsigned long long>(requirements.size));
        vkDestroyBuffer(device, buffer, nullptr);
        buffer = VK_NULL_HANDLE;
        return false;
    }
    VkMemoryAllocateInfo allocate_info{};
    allocate_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocate_info.allocationSize = requirements.size;
    allocate_info.memoryTypeIndex = type_index;
    if (vkAllocateMemory(device, &allocate_info, nullptr, &memory) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: vkAllocateMemory failed for a %llu byte buffer\n",
                     static_cast<unsigned long long>(requirements.size));
        vkDestroyBuffer(device, buffer, nullptr);
        buffer = VK_NULL_HANDLE;
        memory = VK_NULL_HANDLE;
        return false;
    }
    if (vkBindBufferMemory(device, buffer, memory, 0) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: vkBindBufferMemory failed\n");
        vkDestroyBuffer(device, buffer, nullptr);
        vkFreeMemory(device, memory, nullptr);
        buffer = VK_NULL_HANDLE;
        memory = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

void VulkanRenderDevice::destroy_surface(Surface& surface) {
    if (surface.buffer != VK_NULL_HANDLE) {
        // A surface destroyed between staging and flushing (a cleared mesh) would leave
        // a pending copy aimed at a freed buffer. Drop them here; the bytes stay in the
        // batch and are never recorded, which costs the staging size and nothing else.
        for (size_t i = 0; i < pending_copies_.size();) {
            if (pending_copies_[i].destination == surface.buffer) {
                pending_copies_[i] = pending_copies_.back();
                pending_copies_.pop_back();
            } else {
                ++i;
            }
        }
        vkDestroyBuffer(context_->device(), surface.buffer, nullptr);
        surface.buffer = VK_NULL_HANDLE;
    }
    if (surface.memory != VK_NULL_HANDLE) {
        vkFreeMemory(context_->device(), surface.memory, nullptr);
        surface.memory = VK_NULL_HANDLE;
    }
}

bool VulkanRenderDevice::flush_uploads() {
    if (pending_copies_.empty()) {
        return true;
    }
    VkDevice device = context_->device();
    const uint32_t family = upload_queue_family();
    if (family == UINT32_MAX) {
        std::fprintf(stderr, "vulkan_v1: no graphics queue family for the upload\n");
        ++failed_uploads_;
        pending_copies_.clear();
        pending_bytes_.clear();
        return false;
    }

    // One staging buffer for the whole batch, sized from what is actually pending. It
    // is still asked for as host-coherent: at this size the cache flush a non-coherent
    // memory type would need is not worth a second code path, and `--draw-tiny` runs
    // are not sensitive to it either.
    const VkDeviceSize staging_bytes = static_cast<VkDeviceSize>(pending_bytes_.size());
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory staging_memory = VK_NULL_HANDLE;
    if (!create_buffer(staging_bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
                           | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                       staging, staging_memory)) {
        ++failed_uploads_;
        pending_copies_.clear();
        pending_bytes_.clear();
        return false;
    }

    void* mapped = nullptr;
    bool ok = vkMapMemory(device, staging_memory, 0, staging_bytes, 0, &mapped) == VK_SUCCESS;
    if (ok) {
        std::memcpy(mapped, pending_bytes_.data(), static_cast<size_t>(staging_bytes));
        vkUnmapMemory(device, staging_memory);
    } else {
        std::fprintf(stderr, "vulkan_v1: vkMapMemory failed for the staging buffer\n");
    }

    VkCommandPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool_info.queueFamilyIndex = family;
    VkCommandPool pool = VK_NULL_HANDLE;
    ok = ok && vkCreateCommandPool(device, &pool_info, nullptr, &pool) == VK_SUCCESS;

    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (ok) {
        VkCommandBufferAllocateInfo allocate_info{};
        allocate_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocate_info.commandPool = pool;
        allocate_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate_info.commandBufferCount = 1;
        ok = vkAllocateCommandBuffers(device, &allocate_info, &cmd) == VK_SUCCESS;
    }
    if (ok) {
        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        ok = vkBeginCommandBuffer(cmd, &begin_info) == VK_SUCCESS;
    }
    if (ok) {
        // One vkCmdCopyBuffer per destination, all inside the same command buffer: the
        // per-surface buffers are separate objects, so the copy regions cannot share a
        // call the way they share the submit and the staging buffer.
        for (const PendingCopy& copy : pending_copies_) {
            VkBufferCopy region{};
            region.srcOffset = copy.offset;
            region.dstOffset = 0;
            region.size = copy.size;
            vkCmdCopyBuffer(cmd, staging, copy.destination, 1, &region);
        }
        // The barrier the per-surface version was missing. A fence orders the transfer
        // against the HOST; it does not make the writes visible to the vertex fetch in a
        // later submission. One global memory barrier covers every buffer in the batch.
        VkMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 1, &barrier, 0, nullptr,
                             0, nullptr);
        ok = vkEndCommandBuffer(cmd) == VK_SUCCESS;
    }

    VkFenceCreateInfo fence_info{};
    fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    VkFence fence = VK_NULL_HANDLE;
    if (ok) {
        ok = vkCreateFence(device, &fence_info, nullptr, &fence) == VK_SUCCESS;
    }
    if (ok) {
        VkSubmitInfo submit_info{};
        submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit_info.commandBufferCount = 1;
        submit_info.pCommandBuffers = &cmd;
        ok = vkQueueSubmit(context_->queue(), 1, &submit_info, fence) == VK_SUCCESS;
    }
    if (ok) {
        ok = vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX) == VK_SUCCESS;
    }

    if (fence != VK_NULL_HANDLE) {
        vkDestroyFence(device, fence, nullptr);
    }
    if (pool != VK_NULL_HANDLE) {
        vkDestroyCommandPool(device, pool, nullptr);
    }
    vkDestroyBuffer(device, staging, nullptr);
    vkFreeMemory(device, staging_memory, nullptr);

    if (!ok) {
        std::fprintf(stderr, "vulkan_v1: the batched upload failed (%zu surfaces)\n",
                     pending_copies_.size());
        ++failed_uploads_;
    }
    pending_copies_.clear();
    pending_bytes_.clear();
    return ok;
}

VulkanRenderDevice::Surface VulkanRenderDevice::stage_surface(const render::SurfaceView& view) {
    Surface surface;
    if (!is_chunk_layout(view)) {
        return surface;  // no buffer, and the caller counts it as refused
    }
    const uint32_t vertex_count = view.streams[0].count;
    const uint32_t stream_count = render::kChunkStreamCount;

    uint64_t offsets[render::kChunkStreamCount] = {0, 0, 0, 0};
    uint64_t total = 0;
    for (uint32_t i = 0; i < stream_count; ++i) {
        offsets[i] = align_to(total, 16);
        total = offsets[i] + static_cast<uint64_t>(view.streams[i].count)
                              * static_cast<uint64_t>(view.streams[i].stride);
    }
    const uint64_t index_offset = align_to(total, 16);
    const bool indexed = view.index_bytes != nullptr && view.index_count != 0;
    const uint64_t index_size = indexed
        ? static_cast<uint64_t>(view.index_count)
              * (view.index_format == render::IndexFormat::kUint16 ? 2u : 4u)
        : 0;
    total = index_offset + index_size;
    if (total == 0) {
        return surface;
    }

    if (!create_buffer(total,
                       VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT
                           | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                       VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, surface.buffer, surface.memory)) {
        return surface;
    }

    // Appended into the batch at a 4-byte boundary, which is what vkCmdCopyBuffer wants
    // of a srcOffset; the 16-byte alignment inside the surface is for the destination
    // and is unchanged.
    const uint64_t staging_offset = align_to(pending_bytes_.size(), 4);
    pending_bytes_.resize(static_cast<size_t>(staging_offset + total), 0);
    uint8_t* base = pending_bytes_.data() + staging_offset;
    for (uint32_t i = 0; i < stream_count; ++i) {
        const render::VertexStream& stream = view.streams[i];
        std::memcpy(base + offsets[i], stream.data,
                    static_cast<size_t>(stream.count) * stream.stride);
    }
    if (indexed) {
        std::memcpy(base + index_offset, view.index_bytes, static_cast<size_t>(index_size));
    }
    PendingCopy copy;
    copy.destination = surface.buffer;
    copy.offset = staging_offset;
    copy.size = total;
    pending_copies_.push_back(copy);

    surface.vertex_count = vertex_count;
    surface.index_count = view.index_count;
    surface.indexed = indexed;
    surface.index_type = view.index_format == render::IndexFormat::kUint16 ? VK_INDEX_TYPE_UINT16
                                                                        : VK_INDEX_TYPE_UINT32;
    for (uint32_t i = 0; i < stream_count; ++i) {
        surface.stream_offsets[i] = offsets[i];
    }
    surface.index_offset = index_offset;
    return surface;
}

uint32_t VulkanRenderDevice::add_surface(render::MeshHandle mesh,
                                         const render::SurfaceView& surface) {
    MeshSlot* slot = find_mesh(mesh);
    if (slot == nullptr) {
        return UINT32_MAX;
    }
    Surface staged = stage_surface(surface);
    if (staged.buffer == VK_NULL_HANDLE) {
        ++skipped_surfaces_;
        std::fprintf(stderr,
                     "vulkan_v1: a surface was refused (layout %u streams); only the engine's "
                     "chunk layout is drawable by this pipeline\n",
                     surface.stream_count);
        return UINT32_MAX;
    }
    slot->surfaces.push_back(staged);
    return static_cast<uint32_t>(slot->surfaces.size() - 1);
}

} // namespace vk1
