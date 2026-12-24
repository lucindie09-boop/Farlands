#pragma once

// What a light change needs from the layer above it: "the vertices of these chunks
// are stale". Nothing more.
//
// `LightPropagator` knows when light moved and which chunks it moved in; it does not
// need to know what a mesh is, how one is built, or that the thing building it owns a
// Godot node. Before this header it took a `MeshManager*`, which made `src/lighting`
// -- one of the directories `cmake --build --preset debug --target enginefree` holds -- include the one component that
// cannot be built without the engine, and so a second renderer could not link the
// light pass at all.
//
// Two names rather than a callback vector because they are the two things the mesh
// layer already distinguishes: one chunk (a single hue arrives at a border) and a
// 3x3x3 neighbourhood (a region pass touched a whole column of them).

#include <cstdint>

namespace VoxelEngine {

class LightRemeshTarget {
public:
    virtual ~LightRemeshTarget() = default;

    // One chunk's vertices depend on light that just changed.
    virtual void mark_chunk_dirty_for_light(int32_t cx, int32_t cy, int32_t cz) = 0;

    // The chunk at the centre, plus its 26 neighbours: what a region pass dirties.
    virtual void mark_chunks_dirty_for_light(int32_t center_cx, int32_t center_cy,
                                             int32_t center_cz) = 0;
};

} // namespace VoxelEngine
