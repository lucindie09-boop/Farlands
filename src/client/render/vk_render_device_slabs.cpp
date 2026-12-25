// The device-local arena behind the render device's surfaces: a few large buffers,
// each surface a range inside one, instead of one VkBuffer (and one VMA allocation)
// per chunk surface.
//
// Streaming at render distance 32 holds thousands of surfaces alive and rebuilds
// them continuously; the per-surface buffers were thousands of Vulkan objects for
// bytes the draw path only ever reads at an offset. Slabs are 64 MiB each (or a
// surface's own size when larger), every range is 256-byte aligned, and each slab's
// free map is sorted and coalesced on release so adjacent holes become one range.
//
// A range destroyed by a mesh rebuild may still be named by the previous frame's
// command buffer and by an upload copy already submitted. The caller retires it until
// `begin_frame` (which waits the frame fence), after first waiting out any
// in-flight upload that targets the range.

#include "src/client/render/vk_render_device.hpp"

#include <iterator>
#include <utility>

namespace vk1 {
namespace {

// 64 MiB, not 16: the indirect array names at most kSlabCapacity slabs, and at
// render distance 96 the streamed world needs ~3 GiB of vertex data -- at 16 MiB
// that was ~190 slabs against a 128-entry shader array, silently dropping every
// surface past the cap. Larger slabs cut the count ~4x for the same bytes.
constexpr VkDeviceSize kSlabBytes = static_cast<VkDeviceSize>(64) * 1024u * 1024u;
constexpr VkDeviceSize kRangeAlignment = 256u;

VkDeviceSize align_up(VkDeviceSize value, VkDeviceSize alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

} // namespace

bool VulkanRenderDevice::allocate_range(VkDeviceSize size, uint32_t& slab,
                                        VkDeviceSize& offset) {
    if (size == 0) {
        return false;
    }
    const VkDeviceSize need = align_up(size, kRangeAlignment);
    for (size_t i = 0; i < slabs_.size(); ++i) {
        auto& free = slabs_[i].free;
        for (auto it = free.begin(); it != free.end(); ++it) {
            if (it->second < need) {
                continue;
            }
            offset = it->first;
            slab = static_cast<uint32_t>(i);
            if (it->second == need) {
                free.erase(it);
            } else {
                const VkDeviceSize rest_offset = it->first + need;
                const VkDeviceSize rest_size = it->second - need;
                free.erase(it);
                free.emplace(rest_offset, rest_size);
            }
            return true;
        }
    }
    // No slab fits: add one big enough for this surface (a large far-field tile can
    // exceed the normal slab), leaving the rest of it for later surfaces.
    const VkDeviceSize capacity = align_up(size > kSlabBytes ? size : kSlabBytes, kSlabBytes);
    Slab fresh;
    if (!create_buffer(capacity,
                       VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT
                           | VK_BUFFER_USAGE_TRANSFER_DST_BIT
                           | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       false, fresh.buffer, fresh.allocation)) {
        return false;
    }
    fresh.capacity = capacity;
    slabs_.push_back(std::move(fresh));
    ++slab_serial_;
    auto& free = slabs_.back().free;
    free.emplace(need, capacity - need);
    slab = static_cast<uint32_t>(slabs_.size() - 1);
    offset = 0;
    return true;
}

void VulkanRenderDevice::free_range(uint32_t slab, VkDeviceSize offset, VkDeviceSize size) {
    if (slab >= slabs_.size() || size == 0) {
        return;
    }
    size = align_up(size, kRangeAlignment);
    auto& free = slabs_[slab].free;
    auto next = free.lower_bound(offset);
    // Merge with the range just before, then with the one just after, so adjacent
    // frees become one hole a larger surface can use.
    if (next != free.begin()) {
        auto prev = std::prev(next);
        if (prev->first + prev->second == offset) {
            offset = prev->first;
            size += prev->second;
            free.erase(prev);
        }
    }
    if (next != free.end() && offset + size == next->first) {
        size += next->second;
        free.erase(next);
    }
    free.emplace(offset, size);
}

void VulkanRenderDevice::release_retired_ranges() {
    // Only this slot's list: it holds ranges retired while this slot's last frame
    // was recording, and the only submissions that could name them are that frame's
    // and earlier ones -- all complete now that the slot's fence has signalled (the
    // queue is in order). The other slot's list waits for its own begin_frame: its
    // last submission may still be reading those ranges.
    std::vector<RetiredRange>& retired = retired_ranges_[context_->frame_slot()];
    for (const RetiredRange& range : retired) {
        free_range(range.slab, range.offset, range.size);
    }
    retired.clear();
}

// Called once the device's last frame is waited: every range is dead now, and the
// whole slabs go back to VMA.
void VulkanRenderDevice::destroy_slabs() {
    for (std::vector<RetiredRange>& retired : retired_ranges_) {
        retired.clear();
    }
    for (Slab& slab : slabs_) {
        if (slab.buffer != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), slab.buffer, slab.allocation);
        }
        slab = Slab{};
    }
    slabs_.clear();
    ++slab_serial_;
}

} // namespace vk1
