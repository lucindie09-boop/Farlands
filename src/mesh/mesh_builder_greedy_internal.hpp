#ifndef FARLANDS_MESH_BUILDER_GREEDY_INTERNAL_HPP
#define FARLANDS_MESH_BUILDER_GREEDY_INTERNAL_HPP

// -----------------------------------------------------------------------------
// Shared by mesh_builder_greedy.cpp and mesh_builder_greedy_vertical.cpp: the
// light-similarity test both merge passes ask before extending a run. Was a
// file-local helper; `inline` now that two translation units share it.
// -----------------------------------------------------------------------------

#include "mesh/mesh_builder.hpp"
#include "core/light_packing.hpp"

#include <cstdint>

namespace VoxelEngine {

inline constexpr uint8_t kLightMergeThreshold = 2;

inline bool lights_similar_enough(uint16_t a, uint16_t b) {
    // The merge probe's whole point: light stops mattering to the run key.
    if (MeshBuilder::merge_probe()) {
        return true;
    }
    uint8_t dr = (unpack_r(a) > unpack_r(b)) ? (unpack_r(a) - unpack_r(b)) : (unpack_r(b) - unpack_r(a));
    uint8_t dg = (unpack_g(a) > unpack_g(b)) ? (unpack_g(a) - unpack_g(b)) : (unpack_g(b) - unpack_g(a));
    uint8_t db = (unpack_b(a) > unpack_b(b)) ? (unpack_b(a) - unpack_b(b)) : (unpack_b(b) - unpack_b(a));
    uint8_t ds = (unpack_sky(a) > unpack_sky(b)) ? (unpack_sky(a) - unpack_sky(b)) : (unpack_sky(b) - unpack_sky(a));
    // Sky must count too: at a cave mouth / overhang the block channels can be
    // identical while sky steps 15->0, and a merged face spanning that boundary
    // would render flat (a hard border) instead of a smooth gradient.
    return dr <= kLightMergeThreshold && dg <= kLightMergeThreshold
        && db <= kLightMergeThreshold && ds <= kLightMergeThreshold;
}

} // namespace VoxelEngine

#endif // FARLANDS_MESH_BUILDER_GREEDY_INTERNAL_HPP
