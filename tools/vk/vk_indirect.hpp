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

#include "tools/vk/vk_allocator.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>

namespace vk1 {

class Context;

class IndirectParams {
public:
    // Draws between two vkCmdDrawIndirect calls. Large enough that a typical
    // frame emits one call per pass; the device re-emits mid-pass on overflow.
    static constexpr uint32_t kCapacity = 8192;
    // The most slab buffers the shader's `slabs[]` array can name. Each slab is
    // 16 MiB, so this bounds resident geometry at 2 GiB -- far past anything the
    // streamed worlds here build. The shader's array is declared with the same
    // number; the two must move together.
    static constexpr uint32_t kSlabCapacity = 128;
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
    // The params set for one pass; binds `buffer_` at that pass's parameter
    // region, which is what makes DrawIndex 0 the region's first draw.
    [[nodiscard]] VkDescriptorSet params_set(uint32_t pass) const { return sets_[pass]; }

    [[nodiscard]] VkBuffer buffer() const { return buffer_; }
    // Byte offset of `pass`'s command region inside `buffer_`, for
    // vkCmdDrawIndirect's `offset` argument.
    [[nodiscard]] VkDeviceSize command_offset(uint32_t pass) const;
    // The same for the indexed-command region (VkDrawIndexedIndirectCommand),
    // which sits after both passes' plain command regions.
    [[nodiscard]] VkDeviceSize indexed_command_offset(uint32_t pass) const;
    // Mapped write cursors: `params(pass) + count * kParamBytes` and
    // `commands(pass) + count * kCommandBytes` is where the next draw goes.
    [[nodiscard]] uint8_t* params(uint32_t pass) const;
    [[nodiscard]] VkDrawIndirectCommand* commands(uint32_t pass) const;
    [[nodiscard]] VkDrawIndexedIndirectCommand* indexed_commands(uint32_t pass) const;
    [[nodiscard]] VmaAllocation allocation() const { return allocation_; }

    // Rewrites binding 1 of both pass sets: `slabs[i]` names the i-th slab
    // buffer, and every slot past `count` repeats `fallback` (the params buffer
    // itself -- a valid STORAGE_BUFFER a stray index can safely read). Called by
    // the device only when the slab set changes; `count` must not exceed
    // kSlabCapacity.
    void sync_slabs(const VkBuffer* slabs, uint32_t count, VkBuffer fallback);

private:
    Context* context_ = nullptr;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet sets_[kPassCount] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    VkBuffer buffer_ = VK_NULL_HANDLE;
    VmaAllocation allocation_ = VK_NULL_HANDLE;
    void* mapped_ = nullptr;
};

} // namespace vk1

#endif // FARLANDS_VK_INDIRECT_HPP
