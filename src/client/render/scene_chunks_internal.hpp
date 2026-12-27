#ifndef FARLANDS_SCENE_CHUNKS_INTERNAL_HPP
#define FARLANDS_SCENE_CHUNKS_INTERNAL_HPP

// -----------------------------------------------------------------------------
// What scene_chunks.cpp and scene_chunks_light.cpp share: the region's chunk-Y
// span, the `ChunkMap` neighbour lookup both files' passes make, the millisecond
// helper, and the light pass's report. Split out of scene_chunks.cpp's
// anonymous namespace when the light passes moved to their own file; the names
// are qualified because a header does not inherit an includer's `using`.
// -----------------------------------------------------------------------------

#include "core/chunk_data.hpp"
#include "core/chunk_map.hpp"

#include <chrono>
#include <cstdint>

namespace vk1 {
namespace detail {

struct SceneBounds;

// Four chunk layers straddling the terrain surface: layers 16..19 are y 512..639,
// and the seeded terrain under this 16-column window peaks at y 612, so the region
// holds solid chunks below the ground, chunks the surface cuts through, and air
// above it. Two earlier spans were wrong in the same way and both looked right in
// the run log: 5..9 (y 160..319) is entirely underground, and 8..11 (y 256..383)
// reported `highest solid 383`, which was not the terrain's height but the
// region's own ceiling -- the ground was cut off inside the mesh, so its top faces
// were not faces the game has, and the light pass's "open sky above" for the top
// layer was false. The check on any span is `highest solid y` strictly inside it,
// which this one passes: 612 against a 639 ceiling.
inline constexpr int32_t kSceneChunkYFirst = 16;
inline constexpr int32_t kSceneChunkYLast = 19;

// The region's neighbour lookup: out of the region is `nullptr`, never a lookup
// the map would answer -- a chunk that was not generated must not be meshed or
// lit against, and the passes depend on that to keep the outer wall honest.
inline VoxelEngine::ChunkData* scene_chunk_at(VoxelEngine::ChunkMap& map,
                                              int32_t columns, int32_t cx, int32_t cy,
                                              int32_t cz) {
    if (cx < 0 || cx >= columns || cz < 0 || cz >= columns || cy < kSceneChunkYFirst
        || cy > kSceneChunkYLast) {
        return nullptr;
    }
    return map.get_chunk_data(cx, cy, cz);
}

// Milliseconds between two readings, the same `duration<double, milli>` idiom the
// whole-region total in scene_chunks.cpp uses.
inline double scene_ms_between(std::chrono::steady_clock::time_point from,
                               std::chrono::steady_clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
}

// What the light passes count for the run's report line: which early-out each
// chunk's column pass took, how many chunks the lateral settle visited and
// changed, and the two halves of the install stage's milliseconds.
struct SceneLightReport {
    int32_t open_sky_boundary = 0;
    int32_t filled_sky = 0;
    int32_t filled_dark = 0;
    int32_t scanned = 0;
    int32_t shaded_chunks = 0;
    int32_t lateral_changed = 0;
    double column_pass_ms = 0.0;
    double lateral_ms = 0.0;
};

// The region's two light passes over every generated chunk: the top-down sky
// column pass, then the sideways settle the world runs as each chunk is
// installed. Adds its milliseconds into `bounds.light_ms` like the install pass
// does, and fills `report` for the summary line.
void light_region_chunks(VoxelEngine::ChunkMap& map, int32_t columns,
                         SceneBounds& bounds, SceneLightReport& report);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_SCENE_CHUNKS_INTERNAL_HPP
