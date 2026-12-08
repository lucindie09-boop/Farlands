// The upload half of the Vulkan render device: one surface's bytes onto the GPU.
//
// `add_surface` is called on the frame thread outside a frame, so there is no
// command buffer open to record into and no reason to keep one around: each call
// creates a host-visible staging buffer, packs the streams and the indices into it,
// submits ONE transfer with a fence, waits, and frees the staging buffer. That is
// the slow and obviously-correct path -- a ring buffer and a transfer queue are the
// fix for a loader that uploads thousands of surfaces a second, and V1 uploads a
// few dozen, once, before the loop starts. Saying that here is the point: the next
// person should not read this as a design for streaming.
//
// ONE ASSUMPTION, and it is the one thing this file needs from the context that the
// frozen interface does not expose: the queue `Context::queue()` returns is the
// device's graphics queue, i.e. the first queue family that advertises graphics.
// The command pool below is created on that family, and a pool may only submit its
// buffers to a queue from the same family. V1 creates one queue for graphics and
// presentation, so in practice there is exactly one family this can be; if the
// context ever gains a queue of its own choosing, the fix is one accessor
// (`uint32_t queue_family() const` in vk_context.hpp, agent A's file) and this
// function becomes a call to it.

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
        vkDestroyBuffer(context_->device(), surface.buffer, nullptr);
        surface.buffer = VK_NULL_HANDLE;
    }
    if (surface.memory != VK_NULL_HANDLE) {
        vkFreeMemory(context_->device(), surface.memory, nullptr);
        surface.memory = VK_NULL_HANDLE;
    }
}

bool VulkanRenderDevice::copy_buffer(VkBuffer destination, VkDeviceSize size,
                                     const void* bytes) const {
    VkDevice device = context_->device();
    const uint32_t family = upload_queue_family();
    if (family == UINT32_MAX) {
        std::fprintf(stderr, "vulkan_v1: no graphics queue family for the upload\n");
        return false;
    }
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory staging_memory = VK_NULL_HANDLE;
    if (!create_buffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
                           | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                       staging, staging_memory)) {
        return false;
    }
    void* mapped = nullptr;
    if (vkMapMemory(device, staging_memory, 0, size, 0, &mapped) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: vkMapMemory failed for the staging buffer\n");
        vkDestroyBuffer(device, staging, nullptr);
        vkFreeMemory(device, staging_memory, nullptr);
        return false;
    }
    std::memcpy(mapped, bytes, static_cast<size_t>(size));
    vkUnmapMemory(device, staging_memory);

    // One pool and one fence per upload: a pool is cheap next to the allocation it
    // serves, and V1 does a few dozen of these in its whole life.
    VkCommandPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool_info.queueFamilyIndex = family;
    VkCommandPool pool = VK_NULL_HANDLE;
    bool ok = vkCreateCommandPool(device, &pool_info, nullptr, &pool) == VK_SUCCESS;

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
        VkBufferCopy region{};
        region.size = size;
        vkCmdCopyBuffer(cmd, staging, destination, 1, &region);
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
        // Waiting on the fence is the whole synchronisation: the staging buffer is
        // read only by this transfer, and nothing else is reading the destination
        // yet -- the surface is not in a mesh until upload_surface returns.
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
        std::fprintf(stderr, "vulkan_v1: the one-shot upload failed\n");
    }
    return ok;
}

VulkanRenderDevice::Surface VulkanRenderDevice::upload_surface(const render::SurfaceView& view) {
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

    // The packed image first, so the copy below is one memcpy into mapped memory
    // and one transfer: it costs a second copy of bytes a few dozen times per run,
    // which is the trade the file comment already makes.
    std::vector<uint8_t> packed(static_cast<size_t>(total), 0);
    for (uint32_t i = 0; i < stream_count; ++i) {
        const render::VertexStream& stream = view.streams[i];
        std::memcpy(packed.data() + offsets[i], stream.data,
                    static_cast<size_t>(stream.count) * stream.stride);
    }
    if (indexed) {
        std::memcpy(packed.data() + index_offset, view.index_bytes,
                    static_cast<size_t>(index_size));
    }

    if (!create_buffer(total,
                       VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT
                           | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                       VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, surface.buffer, surface.memory)) {
        return surface;
    }
    if (!copy_buffer(surface.buffer, total, packed.data())) {
        destroy_surface(surface);
        return surface;
    }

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
    Surface uploaded = upload_surface(surface);
    if (uploaded.buffer == VK_NULL_HANDLE) {
        ++skipped_surfaces_;
        std::fprintf(stderr,
                     "vulkan_v1: a surface was refused (layout %u streams); only the engine's "
                     "chunk layout is drawable by this pipeline\n",
                     surface.stream_count);
        return UINT32_MAX;
    }
    slot->surfaces.push_back(uploaded);
    return static_cast<uint32_t>(slot->surfaces.size() - 1);
}

} // namespace vk1
