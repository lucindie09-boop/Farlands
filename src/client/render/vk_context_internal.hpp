#ifndef FARLANDS_VK_CONTEXT_INTERNAL_HPP
#define FARLANDS_VK_CONTEXT_INTERNAL_HPP

// -----------------------------------------------------------------------------
// What the Context's three parts share: the frame-slot count every per-slot
// array is sized by, the query-pool capacities, the reticle tile's side, and the
// one failure line every Vulkan call reports through. `Context::kFrameSlots`
// forwards the first so the public constant stays the one callers name.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace context_detail {

inline constexpr uint32_t kFrameSlots = 2;
// One timestamp pair per render pass plus the frame's start timestamp, all read back
// after the frame's fence has signalled. The pool holds a slot's worth of queries a
// frame slot, at `slot * kGpuQuerySlots`.
inline constexpr uint32_t kGpuQuerySlots = 24;
// `kCommandCapacity * kPassCount` of vk_indirect.hpp is the most draws one frame can
// emit, so the occlusion pool holds that a slot.
inline constexpr uint32_t kOcclusionSlots = 131072;
// The block of the frame the reticle's contrast reads: the scene image's own bytes
// around the screen's centre. The longest row it can draw is far shorter than this.
inline constexpr int32_t kFrameTileSide = 192;

inline void log_failure(const char* what) {
    std::fprintf(stderr, "vulkan_v1: %s failed\n", what);
}

} // namespace context_detail
} // namespace vk1

#endif // FARLANDS_VK_CONTEXT_INTERNAL_HPP
