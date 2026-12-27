#ifndef FARLANDS_WORLD_UPDATER_RADIUS_HPP
#define FARLANDS_WORLD_UPDATER_RADIUS_HPP

// The drawn-world radius constants, split out of world/world_updater.hpp: how far
// past the render distance the loaded world keeps drawing, which is the unload
// hysteresis and the far mode's inner-disc measurement in one place.

#include "core/chunk_coords.hpp"

#include <cstdint>

namespace VoxelEngine {

// The hysteresis the unload pass keeps: a chunk survives until it is this many chunks
// past the render distance (see WorldUpdater::update_unload). It is also what says how far
// the world DRAWS, because a retained chunk keeps its mesh and its mesh is what is on
// screen -- so the far mode's inner disc is cut from that drawn radius rather than from
// the streaming one (see the client's render-distance setter). A disc inside the
// world's own edge is a disc of far-field cells laid over real terrain, at a height the
// two agree on only where the coarse sampling happens to cross the real surface, and what
// that looks like is chunks hidden under a cell and cells cutting through chunks at once.
inline constexpr int32_t kChunkRetentionChunks = 2;

// The radius the loaded world draws to, in blocks, from a render distance in CHUNKS: the
// render distance, the retained rings, and one more chunk for the width of the last ring
// -- a chunk centred on the far edge spans a whole chunk past it.
inline int32_t world_drawn_radius_blocks(int32_t render_distance_chunks) {
    return (render_distance_chunks + kChunkRetentionChunks + 1) * CHUNK_WIDTH;
}

} // namespace VoxelEngine

#endif // FARLANDS_WORLD_UPDATER_RADIUS_HPP
