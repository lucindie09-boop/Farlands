// The upload half of the Vulkan render device: surfaces moved to the GPU in one batch,
// asynchronously.
//
// `add_surface` is called on the frame thread outside a frame, and the V1 driver's
// region pass calls it once per surface -- 182 times in a row for a 16-column region.
// The first version of this file staged, submitted and waited per surface, which mea-
// sured 205 ms for those 182 at about 1.1 ms each. Almost none of that is the bytes: a
// surface here is tens of kilobytes, and 1.1 ms is what a queue round trip costs.
//
// So a surface is staged rather than uploaded: its device-local buffer is created (an
// allocation, no GPU work) and its packed bytes are appended to one growing host
// buffer. `flush_uploads` moves the whole batch with ONE staging buffer, ONE command
// buffer recording every copy and ONE submit -- and no wait. The batch goes into
// `in_flight_` and a later frame polls its fence (`reap_uploads`), so a streaming frame
// that has just received chunks no longer stalls on the GPU it has only queued work for.
// That wait was the named suspect for the 8 frames of 600 over 16.7 ms the streaming
// run reported.
//
// What makes not waiting correct, and the three consequences to know about:
//   - The copies are submitted on the device's graphics queue before the frame's own
//     draw submission, and submissions on one queue execute in order, so the copies are
//     done first; the vkCmdPipelineBarrier inside the batch makes them visible to the
//     vertex fetch. The same-queue case needs no semaphore.
//   - A batch owns its fence, command pool and staging buffer until the fence signals.
//     Those Vulkan objects are now reused across batches (`vk_render_device_batch.cpp`)
//     and handed back when the fence signals; the staging blocks return to the arena.
//   - `render::RenderDevice` has no flush of its own, so the batch is drained by
//     `flush()` (one call in vk_render_device_draw.cpp) before it records a draw. A
//     surface staged and then never flushed has bytes on no device.
//   - a mesh cleared between staging and flushing has its copies dropped here, because
//     they name a buffer that is about to stop existing; a mesh cleared while a
//     submitted copy still targets it is the one case that waits, since the buffer may
//     not be freed while the GPU writes it.
//
// A surface's bytes are a range in one of the device's slabs
// (`vk_render_device_slabs.cpp`), so a copy lands at an offset of a shared buffer and
// the draw path binds that buffer with the range's absolute offsets. One VkBuffer per
// chunk surface was thousands of allocations for bytes only the draw path reads.
//
// ONE ASSUMPTION: the queue `Context::queue()` returns is the device's graphics queue, i.e.
// the first family advertising graphics. The command pool is created on that family, and a
// pool may only submit its buffers to a queue from the same family. V1 creates one queue for
// graphics and presentation, so `graphics_queue_family()` is that family and the context's
// accessor is what this uses.

#include "tools/vk/vk_render_device.hpp"

#include "tools/vk/vk_liquid_frames.hpp"

#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

namespace vk1 {
namespace {

// Which of V1's two pipelines a surface's layout belongs to, or none. The vertex
// input state of each pipeline is frozen to its own layout, so a surface is checked
// against the one it claims. Checking it here rather than at draw time means an
// unsupported surface is refused once, with a count the driver can print, instead
// of being recorded into a frame and rendering garbage.
//
// There are two because V1 draws two things: the chunk surface (24 bytes, four
// streams, indexed) and the far field's (44 bytes, four streams, deindexed triangle
// soup). Both are declared in render/render_device.hpp, so nothing here is a second
// source of truth for either.
enum class SurfaceLayout { kChunk, kLod, kNone };

// One layout's own table, checked against every stream of a view. Both layouts are
// FOUR streams, so the stream count cannot tell them apart -- the strides, formats
// and usages can, and each table is checked in full rather than by its first entry.
bool matches_layout(const render::SurfaceView& view, uint32_t count, const uint32_t* strides,
                    const render::AttributeFormat* formats,
                    const render::AttributeUsage* usages) {
    if (view.streams == nullptr || view.stream_count != count) {
        return false;
    }
    for (uint32_t i = 0; i < count; ++i) {
        const render::VertexStream& stream = view.streams[i];
        if (stream.data == nullptr || stream.count == 0) {
            return false;
        }
        if (stream.count != view.streams[0].count) {
            return false;  // the streams are one vertex each, in parallel arrays
        }
        if (stream.stride != strides[i] || stream.format != formats[i]
            || stream.usage != usages[i]) {
            return false;
        }
    }
    return view.index_bytes == nullptr || view.index_count != 0;
}

SurfaceLayout surface_layout(const render::SurfaceView& view) {
    if (matches_layout(view, render::kChunkStreamCount, render::kChunkStreamStrides,
                       render::kChunkStreamFormats, render::kChunkStreamUsages)) {
        return SurfaceLayout::kChunk;
    }
    if (matches_layout(view, render::kLodStreamCount, render::kLodStreamStrides,
                       render::kLodStreamFormats, render::kLodStreamUsages)) {
        return SurfaceLayout::kLod;
    }
    return SurfaceLayout::kNone;
}

uint64_t align_to(uint64_t value, uint64_t alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

// Batches allowed to be in flight at once. Four is far more than a frame's arrivals and
// small enough that the staging bytes stay a rounding error; reaching it is the only
// remaining path that blocks on a transfer.
constexpr size_t kMaxInFlightBatches = 4;

} // namespace

uint32_t VulkanRenderDevice::upload_queue_family() const {
    // See the file comment: the context's queue is the graphics one.
    return context_->graphics_queue_family();
}

bool VulkanRenderDevice::create_buffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                       bool host_visible, VkBuffer& buffer,
                                       VmaAllocation& allocation) const {
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = size;
    buffer_info.usage = usage;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    // VMA chooses the memory type from the buffer's own requirements and the usage
    // hint, which is the part the old hand-rolled `memory_type` call did for one
    // buffer at a time -- and the part that stops every surface from being its own
    // device allocation. A host-visible buffer is written once and never read back,
    // so the sequential-write flag is the honest one.
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    if (host_visible) {
        allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    }
    if (vmaCreateBuffer(context_->allocator(), &buffer_info, &allocation_info, &buffer,
                        &allocation, nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: vmaCreateBuffer(%llu) failed\n",
                     static_cast<unsigned long long>(size));
        buffer = VK_NULL_HANDLE;
        allocation = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

void VulkanRenderDevice::destroy_surface(Surface& surface) {
    if (surface.buffer != VK_NULL_HANDLE) {
        const auto overlaps = [&surface](const PendingCopy& copy) {
            return copy.destination == surface.buffer
                   && copy.dst_offset < surface.range_offset + surface.range_size
                   && surface.range_offset < copy.dst_offset + copy.size;
        };
        // A surface destroyed between staging and flushing (a cleared mesh) would leave
        // a pending copy aimed at a range about to be reused. Drop every copy that
        // writes this range; other ranges in the same slab are untouched.
        for (size_t i = 0; i < pending_copies_.size();) {
            if (overlaps(pending_copies_[i])) {
                pending_copies_[i] = pending_copies_.back();
                pending_copies_.pop_back();
            } else {
                ++i;
            }
        }
        // A copy that was already submitted cannot be dropped the same way: the GPU is
        // still writing this range, so the batch holding it has to land before the range
        // can be handed to another surface. This is the one wait left in the upload path,
        // and it only costs anything for a mesh cleared in the frame its bytes were queued.
        bool queued = false;
        for (const InFlight& batch : in_flight_) {
            for (const PendingCopy& copy : batch.copies) {
                if (overlaps(copy)) {
                    queued = true;
                    break;
                }
            }
            if (queued) {
                break;
            }
        }
        if (queued) {
            reap_uploads(true);
        }
        // Retire rather than return: the last frame's command buffer may still be drawing
        // with this range, and streaming destroys meshes before the next frame waits its
        // fence. `begin_frame` returns it to its slab once that fence has signalled.
        retired_ranges_.push_back({surface.slab, surface.range_offset, surface.range_size});
        surface = Surface{};
    }
}

void VulkanRenderDevice::reap_uploads(bool all) {
    VkDevice device = context_->device();
    for (size_t i = 0; i < in_flight_.size();) {
        InFlight& batch = in_flight_[i];
        UploadObjects& objects = upload_objects_[batch.objects];
        // A batch that is still copying is left alone: nothing here waits on work the
        // GPU may still be doing, which is the point of the whole change.
        if (!all && vkGetFenceStatus(device, objects.fence) != VK_SUCCESS) {
            ++i;
            continue;
        }
        if (all) {
            vkWaitForFences(device, 1, &objects.fence, VK_TRUE, UINT64_MAX);
        }
        // The fence has signalled, so this slot's pool, command buffer and fence are free
        // to be reset and recorded into by the next batch.
        objects.in_use = false;
        // The GPU has read these: they are the next surface's staging space.
        release_blocks(std::move(batch.blocks));
        batch.blocks.clear();
        if (i + 1 == in_flight_.size()) {
            in_flight_.pop_back();
            continue;
        }
        batch = std::move(in_flight_.back());
        in_flight_.pop_back();
    }
}

bool VulkanRenderDevice::flush_uploads() {
    // The world's liquid faces step here: flush is once a frame and this is the last moment
    // before the frame's draws sample the array. One 16x16 frame into one layer, only when
    // the strip's hold is up (`vk_liquid_frames.cpp`).
    if (textures_ != nullptr) {
        detail::liquid_frames_begin(*context_, *textures_);
        detail::liquid_frames_step(*context_, *textures_);
    }
    // A frame that staged nothing still reaps, so a finished batch's staging memory goes
    // back to the allocator whether or not this frame had work of its own.
    reap_uploads(false);
    if (pending_copies_.empty()) {
        return true;
    }
    // The wait that bounds memory: four batches in flight means the GPU has fallen a
    // whole submission behind, and the oldest has to land before another is queued.
    if (in_flight_.size() >= kMaxInFlightBatches) {
        reap_uploads(true);
    }
    VkDevice device = context_->device();
    const uint32_t family = upload_queue_family();
    if (family == UINT32_MAX) {
        std::fprintf(stderr, "vulkan_v1: no graphics queue family for the upload\n");
        ++failed_uploads_;
        pending_copies_.clear();
        release_blocks(std::move(staging_blocks_));
        staging_blocks_.clear();
        return false;
    }

    // Nothing is allocated and nothing is copied here: the bytes were written straight into
    // the mapped staging arena when the surface was staged (`staging_write`), and the
    // command pool, command buffer and fence come from a reusable slot, so this function's
    // work is recording the copies and the submit.
    size_t slot = 0;
    if (!acquire_upload_objects(family, slot)) {
        ++failed_uploads_;
        pending_copies_.clear();
        release_blocks(std::move(staging_blocks_));
        staging_blocks_.clear();
        return false;
    }
    UploadObjects& objects = upload_objects_[slot];
    VkCommandBuffer cmd = objects.cmd;
    bool ok = true;
    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    ok = vkBeginCommandBuffer(cmd, &begin_info) == VK_SUCCESS;
    if (ok) {
        // Copies are ranges in shared slabs, so consecutive copies that share a staging
        // buffer and a destination slab become one vkCmdCopyBuffer with many regions.
        size_t next = 0;
        while (next < pending_copies_.size()) {
            const VkBuffer source = pending_copies_[next].source;
            const VkBuffer destination = pending_copies_[next].destination;
            std::vector<VkBufferCopy> regions;
            while (next < pending_copies_.size() && pending_copies_[next].source == source
                   && pending_copies_[next].destination == destination) {
                const PendingCopy& copy = pending_copies_[next++];
                VkBufferCopy region{};
                region.srcOffset = copy.offset;
                region.dstOffset = copy.dst_offset;
                region.size = copy.size;
                regions.push_back(region);
            }
            vkCmdCopyBuffer(cmd, source, destination, static_cast<uint32_t>(regions.size()),
                            regions.data());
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

    if (ok) {
        VkSubmitInfo submit_info{};
        submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit_info.commandBufferCount = 1;
        submit_info.pCommandBuffers = &cmd;
        // Submitted, and NOT waited for: the copies run before this frame's draws
        // because both are on the graphics queue and submissions execute in order. The
        // fence is the only witness that the buffers and the slot may be freed.
        ok = vkQueueSubmit(context_->queue(), 1, &submit_info, objects.fence) == VK_SUCCESS;
    }

    if (ok) {
        // Ownership of the staging blocks and destinations moves into `in_flight_`; a later
        // frame frees them once the fence signals and returns the slot to the reuse list.
        InFlight batch;
        batch.objects = slot;
        batch.blocks = std::move(staging_blocks_);
        staging_blocks_.clear();
        batch.copies = std::move(pending_copies_);
        pending_copies_.clear();
        in_flight_.push_back(std::move(batch));
    } else {
        std::fprintf(stderr, "vulkan_v1: the batched upload failed (%zu surfaces)\n",
                     pending_copies_.size());
        ++failed_uploads_;
        objects.in_use = false;
        release_blocks(std::move(staging_blocks_));
        staging_blocks_.clear();
        pending_copies_.clear();
    }
    return ok;
}

VulkanRenderDevice::Surface VulkanRenderDevice::stage_surface(const render::SurfaceView& view) {
    Surface surface;
    if (surface_layout(view) == SurfaceLayout::kNone) {
        return surface;  // no buffer, and the caller counts it as refused
    }
    const uint32_t vertex_count = view.streams[0].count;
    // Both layouts are four streams, which is why one array size serves them; the
    // strides come from the view, so the packing below is layout-agnostic.
    const uint32_t stream_count = view.stream_count;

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

    uint32_t slab = UINT32_MAX;
    VkDeviceSize range_offset = 0;
    if (!allocate_range(total, slab, range_offset)) {
        return surface;
    }

    // Written straight into the mapped block, at a 4-byte boundary, which is what
    // vkCmdCopyBuffer wants of a srcOffset; the 16-byte alignment inside the surface is for
    // the destination and is unchanged.
    VkDeviceSize staging_offset = 0;
    VkBuffer staging_buffer = VK_NULL_HANDLE;
    uint8_t* base = nullptr;
    if (!staging_write(total, staging_offset, staging_buffer, base)) {
        free_range(slab, range_offset, total);
        return Surface{};
    }
    for (uint32_t i = 0; i < stream_count; ++i) {
        const render::VertexStream& stream = view.streams[i];
        std::memcpy(base + offsets[i], stream.data,
                    static_cast<size_t>(stream.count) * stream.stride);
    }
    if (indexed) {
        std::memcpy(base + index_offset, view.index_bytes, static_cast<size_t>(index_size));
    }
    PendingCopy copy;
    copy.destination = slabs_[slab].buffer;
    copy.source = staging_buffer;
    copy.dst_offset = range_offset;
    copy.offset = staging_offset;
    copy.size = total;
    pending_copies_.push_back(copy);

    surface.buffer = copy.destination;
    surface.slab = slab;
    surface.range_offset = range_offset;
    surface.range_size = total;
    surface.vertex_count = vertex_count;
    surface.index_count = view.index_count;
    surface.indexed = indexed;
    surface.index_type = view.index_format == render::IndexFormat::kUint16 ? VK_INDEX_TYPE_UINT16
                                                                        : VK_INDEX_TYPE_UINT32;
    // Absolute in the slab: the draw path binds the buffer and these offsets unchanged.
    for (uint32_t i = 0; i < stream_count; ++i) {
        surface.stream_offsets[i] = range_offset + offsets[i];
    }
    surface.index_offset = range_offset + index_offset;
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
                     "vulkan_v1: a surface was refused (layout %u streams); this device draws "
                     "the engine's chunk layout and the far field's\n",
                     surface.stream_count);
        return UINT32_MAX;
    }
    slot->surfaces.push_back(staged);
    return static_cast<uint32_t>(slot->surfaces.size() - 1);
}

} // namespace vk1
