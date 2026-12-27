#ifndef FARLANDS_VK_INDIRECT_HPP
#define FARLANDS_VK_INDIRECT_HPP

// -----------------------------------------------------------------------------
// The per-draw parameter block the chunk and water shaders pull their vertices
// through, plus the indirect command buffer the device fills each frame.
//
// One VkBuffer serves both: its first half is a STORAGE_BUFFER the vertex shader
// reads as `DrawParams draws[]` (set 2), its second half is an INDIRECT_BUFFER
// `vkCmdDrawIndirect` reads `VkDrawIndirectCommand`s from. Both are written by
// the CPU every frame through one persistent host mapping, so a frame costs a
// memcpy and a flush rather than an allocation or a copy engine round trip.
//
// There is one command/parameter region per PASS (opaque, water), not per draw
// call site: `DrawIndex` (gl_DrawIDARB) restarts at zero for every
// `vkCmdDrawIndirect`, so the water pass's draws index the water region and the
// opaque pass's index the opaque one. The device emits a call whenever a region
// fills and again at the end of the pass, so the capacity only bounds how often
// the call repeats, never how many draws a frame can hold.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>

namespace vk1 {

class IndirectParams {
public:
    // Per-pass ceilings in entries, not emit-batch sizes. Params are per surface
    // and live for the whole frame; commands and indexed commands are read by
    // the GPU at draw execution, long after the CPU wrote them, so both cursors
    // are append-only for the frame and a pass that exceeds a ceiling drops its
    // remaining surfaces rather than overwriting bytes a recorded
    // vkCmdDrawIndirect still has to read. The command regions are sized for
    // the streaming storm (thousands of surfaces, several facing runs each),
    // not for the converged frame.
    static constexpr uint32_t kParamCapacity = 16384;
    static constexpr uint32_t kCommandCapacity = 65536;
    static constexpr uint32_t kIndexedCapacity = 65536;
    // The most slab buffers the shader's `slabs[]` array can name. At 64 MiB a
    // slab this bounds resident geometry at 16 GiB -- far past anything the
    // streamed worlds here build. The shader's array is declared with the same
    // number as its MAXIMUM; the device may bind fewer -- `slab_capacity()` is
    // the count this device's descriptor limits actually allow, and the two
    // limits are why the shader bound is not a promise.
    static constexpr uint32_t kSlabCapacity = 256;
    // How many slab descriptors this device's set layout, pool and writes
    // actually use: kSlabCapacity clamped to what
    // maxPerStageDescriptorStorageBuffers and maxDescriptorSetStorageBuffers
    // leave after binding 0's one buffer. Vulkan guarantees only 4 and 8
    // respectively, so a device that cannot name 256 slabs gets a smaller --
    // still correct -- array; draws never reference a slab past slab_count_.
    [[nodiscard]] uint32_t slab_capacity() const { return slab_capacity_; }
    // The shader's `struct PullDraw` is 64 bytes (the origin vec4, four absolute
    // stream word-offsets, a uvec4 of slab/index/size, and padding); the C++
    // side writes the same layout, so the stride is spelled once here.
    static constexpr uint32_t kParamBytes = 64;
    // `VkDrawIndirectCommand`: vertexCount, instanceCount, firstVertex,
    // firstInstance -- the pull shader turns vertexCount into index_count.
    static constexpr uint32_t kCommandBytes = 16;
    // `VkDrawIndexedIndirectCommand`: indexCount, instanceCount, firstIndex,
    // vertexOffset, firstInstance -- the hardware-indexed twin of the command
    // above, used for surfaces whose slab range doubles as an index buffer.
    static constexpr uint32_t kIndexedCommandBytes = 20;
    static constexpr uint32_t kPassCount = 2;  // opaque, water

    bool create(Context& context);
    void destroy();

    // Set 2 of the chunk and water pipeline layouts.
    [[nodiscard]] VkDescriptorSetLayout set_layout() const { return set_layout_; }
    // The params set for one pass of the CURRENT frame slot; binds `buffer_` at
    // that pass's parameter region, which is what makes DrawIndex 0 the
    // region's first draw. Both exist once per frame slot (vk_context.hpp): the
    // slot's previous use is two frames back, so its fence wait in
    // `begin_frame` is what makes the rewrite safe. Also rewrites binding 1
    // when this slot's sets have not seen the latest slab list yet --
    // `sync_slabs` only writes the slot it ran on, and it is event-driven, so
    // the other slot's sets would otherwise stay unwritten (or stale) until
    // the next slab change lands on its own frame.
    [[nodiscard]] VkDescriptorSet params_set(uint32_t pass) {
        sync_slot_slabs();
        return sets_[slot()][pass];
    }

    [[nodiscard]] VkBuffer buffer() const { return buffer_[slot()]; }
    // Byte offset of `pass`'s command region inside `buffer_`, for
    // vkCmdDrawIndirect's `offset` argument.
    [[nodiscard]] VkDeviceSize command_offset(uint32_t pass) const;
    // The same for the indexed-command region (VkDrawIndexedIndirectCommand),
    // which sits after both passes' plain command regions.
    [[nodiscard]] VkDeviceSize indexed_command_offset(uint32_t pass) const;
    // Mapped write cursors of the current slot: `params(pass) + count *
    // kParamBytes` and `commands(pass) + count * kCommandBytes` is where the
    // next draw goes.
    [[nodiscard]] uint8_t* params(uint32_t pass) const;
    [[nodiscard]] VkDrawIndirectCommand* commands(uint32_t pass) const;
    [[nodiscard]] VkDrawIndexedIndirectCommand* indexed_commands(uint32_t pass) const;
    [[nodiscard]] VmaAllocation allocation() const { return allocation_[slot()]; }

    // Rewrites binding 1 of the current slot's pass sets: `slabs[i]` names the
    // i-th slab buffer, and every slot past `count` repeats that slot's own
    // params buffer -- a valid STORAGE_BUFFER a stray index can safely read.
    // The list is remembered so the other slot's sets get the same write the
    // next time they are bound (`params_set`). Called by the device only when
    // the slab set changes; `count` must not exceed slab_capacity().
    void sync_slabs(const VkBuffer* slabs, uint32_t count);

private:
    // The frame slot being recorded, per vk_context.hpp. Valid only inside the
    // begin/end-frame window every accessor above is called in.
    [[nodiscard]] uint32_t slot() const {
        return context_ != nullptr ? context_->frame_slot() : 0u;
    }

    Context* context_ = nullptr;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    // One params set per (slot, pass): binding 0 names that slot's buffer.
    VkDescriptorSet sets_[Context::kFrameSlots][kPassCount] = {};
    VkBuffer buffer_[Context::kFrameSlots] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    VmaAllocation allocation_[Context::kFrameSlots] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    void* mapped_[Context::kFrameSlots] = {nullptr, nullptr};
    // The last `sync_slabs` list, kept so a slot whose sets missed that call
    // can be rewritten lazily at bind time. `slab_dirty_` marks the slots whose
    // binding 1 does not name this list yet. `slab_buffers_` is sized for the
    // shader's maximum; only `slab_capacity_` entries are ever live.
    VkBuffer slab_buffers_[kSlabCapacity] = {};
    uint32_t slab_capacity_ = 0;
    uint32_t slab_count_ = 0;
    bool slabs_valid_ = false;
    bool slab_dirty_[Context::kFrameSlots] = {true, true};
    void write_slot_slabs(uint32_t slot);
    void sync_slot_slabs() { write_slot_slabs(slot()); }
};

} // namespace vk1

#endif // FARLANDS_VK_INDIRECT_HPP
