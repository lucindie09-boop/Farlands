#ifndef FARLANDS_LIGHT_PROPAGATOR_SKY_INTERNAL_HPP
#define FARLANDS_LIGHT_PROPAGATOR_SKY_INTERNAL_HPP

// The sky-light helpers BOTH sky propagation units need: the modified-mask bit
// layout and the band test the walks share, and the shade-type predicate the
// install pass and the walks both ask. They were file-local to
// light_propagator_sky.cpp before the split, in an anonymous namespace; two
// translation units need them now, so they are `inline` in the enclosing
// namespace rather than duplicated.

#include "core/block_types.hpp"

#include <cstddef>
#include <cstdint>

namespace VoxelEngine {

// The 27-bit modified mask's layout is BlockLightRegion::slot_bit's -- bit
// (dx+1) + (dy+1)*3 + (dz+1)*9 -- so a caller can dirty the meshes of exactly the
// chunks a pass wrote without knowing which pass produced the mask.
[[nodiscard]] inline uint32_t sky_slot_bit(int32_t dcx, int32_t dcy, int32_t dcz) noexcept {
    return 1u << static_cast<uint32_t>((dcx + 1) + (dcy + 1) * 3 + (dcz + 1) * 9);
}

[[nodiscard]] inline bool sky_in_band(int32_t dcx, int32_t dcy, int32_t dcz) noexcept {
    return dcx >= -1 && dcx <= 1 && dcy >= -1 && dcy <= 1 && dcz >= -1 && dcz <= 1;
}

// Whether a cell can hold sky light that arrives sideways: an opaque block cannot,
// and a liquid deliberately does not (see the file header of
// light_propagator_sky.cpp).
[[nodiscard]] inline bool sky_is_shade_type(const BlockType& type) noexcept {
    if (HasProperty(type.properties, BlockProperty::Opaque)) return false;
    return !type.is_liquid();
}

} // namespace VoxelEngine

#endif // FARLANDS_LIGHT_PROPAGATOR_SKY_INTERNAL_HPP
