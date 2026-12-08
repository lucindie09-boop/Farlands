#pragma once

// The two reports the mesh queue publishes about what it has not drawn yet, and
// the numbers the far-region spike accumulates.
//
// They were defined inside mesh_manager.hpp, which is at the 500-line cap; they
// are pure data with no members and no engine types, so they are the part that
// moves out rather than the declarations that cannot leave the class.

#include <cstddef>
#include <cstdint>

namespace VoxelEngine {

// What the frame currently draws for the in-frustum far-tier pending set. The
// categories partition the set: total = no_chunk + empty + no_geometry +
// hidden + drawn_chunk + drawn_region. `solid` and `enclosed` refine
// no_geometry; they are not additional categories.
struct PendingFarGeometry {
    size_t total = 0;
    size_t no_chunk = 0;      // the queue entry has no resident chunk
    size_t empty = 0;         // resident and all air: there is nothing to draw
    size_t no_geometry = 0;   // resident and non-empty, but no instance and no region
    size_t solid = 0;         // of no_geometry: the chunk data is fully solid
    size_t enclosed = 0;      // of solid: the buried test would build no faces
    size_t hidden = 0;        // geometry exists, but nothing currently draws it
    size_t drawn_chunk = 0;   // the chunk's own instance is visible
    size_t drawn_region = 0;  // an active far region lists the chunk
};

// The potential far-tier holes (not drawn, and not a chunk the mesher would
// skip as empty) that a camera-ray pass finds visible through the blocks the
// frame is actually drawing. visible + occluded == total.
struct VisibleFarHoles {
    size_t total = 0;
    size_t visible = 0;
    size_t occluded = 0;
    // Of the visible holes, those whose projected AABB contains at least one
    // unoccluded screen sample. `screen_pixels` is the union of the sample cells
    // they cover (4x4 blocks), so overlapping holes merge instead of adding up.
    size_t screen_visible = 0;
    double screen_pixels = 0.0;
};

// What the FARLANDS_REGION_SPIKE hook measured, in the shape the engine turns
// into its Dictionary. Counts stay integers and the six timings are already in
// milliseconds, converted where they are accumulated rather than at the seam, so
// the seam has only one kind of thing to do (wrap each field).
struct RegionSpikeStats {
    uint64_t regions = 0;
    uint64_t regions_seen = 0;
    uint64_t max_members = 0;
    uint64_t chunks = 0;
    uint64_t bytes = 0;
    uint64_t vertices = 0;
    double snapshot_ms = 0.0;
    double wait_total_ms = 0.0;
    double wait_max_ms = 0.0;
    double hold_total_ms = 0.0;
    double hold_max_ms = 0.0;
    double mesh_ms = 0.0;
    double mesh_max_ms = 0.0;
};

} // namespace VoxelEngine
