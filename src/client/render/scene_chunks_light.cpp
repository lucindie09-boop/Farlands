// The light half of the V1 driver's region build, split from scene_chunks.cpp
// at the file-size cap: the top-down sky column pass every chunk takes, then
// the sideways settle only the shaded chunks take. Both read neighbours through
// the `ChunkMap`, which is why the region is held in that map rather than a
// vector of the same chunks.
//
// What a face is lit by is the cell it points INTO, not the block it belongs
// to: `mesh_builder_faces.cpp` samples `accessor.get_light_packed(x + dx,
// y + dy, z + dz)` for the face's direction (the smooth path then averages the
// four diagonal corners around that cell). So a face is lit by the air in
// front of it, and air with no light makes a black face whatever the texture.
//
// `propagate_sky_light` is a vertical column pass and nothing more: each column
// starts at the light arriving from the chunk above (`chunk_above == nullptr`
// means 15, open sky), steps down through non-opaque blocks by
// `sky_column_step` and writes 0 below the first opaque block. There is no
// lateral spread in it at all, so on its own it leaves every cell that is not
// under open sky at 0 however much sky sits beside it -- which is exactly why
// the world runs a second, sideways pass over each arriving chunk
// (`chunk_world.cpp`, `scatter_sky_light_region`), which is pass two below: it
// runs after every chunk's columns are done, because it reads its neighbours.
//
// The boundary is the real one: the world's generate path passes the chunk above
// (`chunk_world_generate.cpp`) and so does this, top-down, with only the region's
// top layer left assuming open sky -- which the run reports rather than hiding.
//
// Cost warning: a chunk with a real chunk above is always scanned, so this pays
// the full 32,768 cells; the world's worker usually takes the `nullptr` early-out
// and starts each column at 15, so V1's number is the thorough end of that range.

#include "src/client/render/scene_chunks_internal.hpp"

#include "lighting/light_propagator.hpp"
#include "lighting/light_remesh_target.hpp"

#include "src/client/render/vk_scene.hpp"

namespace vk1 {
namespace detail {

void light_region_chunks(VoxelEngine::ChunkMap& map, int32_t columns,
                         SceneBounds& bounds, SceneLightReport& report) {
    auto at = [&](int32_t cx, int32_t cy, int32_t cz) -> VoxelEngine::ChunkData* {
        return scene_chunk_at(map, columns, cx, cy, cz);
    };

    // Pass one: sky light, top-down, every chunk handed the region's own chunk
    // above it.
    for (int32_t cy = kSceneChunkYLast; cy >= kSceneChunkYFirst; --cy) {
        for (int32_t cz = 0; cz < columns; ++cz) {
            for (int32_t cx = 0; cx < columns; ++cx) {
                VoxelEngine::ChunkData& chunk = *at(cx, cy, cz);
                const VoxelEngine::ChunkData* above = at(cx, cy + 1, cz);
                if (above == nullptr) ++report.open_sky_boundary;
                // Which early-out the pass will take, counted by the same
                // conditions it decides with: an all-air chunk under open sky is
                // filled with 15 wholesale, a fully solid one under open sky with
                // 0, and anything else is scanned column by column. A chunk with a
                // real chunk above is always scanned, because that chunk's bottom
                // light can shade this one's top layer.
                if (chunk.is_all_air() && above == nullptr) {
                    ++report.filled_sky;
                } else if (above == nullptr && chunk.fully_solid()) {
                    ++report.filled_dark;
                } else {
                    ++report.scanned;
                }
                const auto light_start = std::chrono::steady_clock::now();
                chunk.propagate_sky_light(above);
                const auto light_end = std::chrono::steady_clock::now();
                const double pass_ms = scene_ms_between(light_start, light_end);
                report.column_pass_ms += pass_ms;
                bounds.light_ms += pass_ms;
            }
        }
    }

    // Pass two: the sideways settle the world runs as each chunk is installed. The
    // column pass leaves every cell that is not under open sky at zero, so without
    // this a cell beside a cliff edge stays dark however much sky is next to it.
    //
    // The public form, which takes its own 3x3x3 band lock and marks meshes through
    // `LightRemeshTarget`; nothing is meshed yet, so the target below is a no-op. The
    // `_locked` form with a hand-built grid was tried first and segfaulted on the
    // first chunk with shade, because the BFS under it still asks the map.
    class NoRemeshTarget final : public VoxelEngine::LightRemeshTarget {
    public:
        void mark_chunk_dirty_for_light(int32_t, int32_t, int32_t) override {}
        void mark_chunks_dirty_for_light(int32_t, int32_t, int32_t) override {}
    } no_remesh;

    VoxelEngine::LightPropagator propagator;
    propagator.set_chunk_map(&map);
    propagator.set_mesh_manager(&no_remesh);
    for (int32_t cy = kSceneChunkYFirst; cy <= kSceneChunkYLast; ++cy) {
        for (int32_t cz = 0; cz < columns; ++cz) {
            for (int32_t cx = 0; cx < columns; ++cx) {
                if (!at(cx, cy, cz)->has_sky_shade()) continue;
                ++report.shaded_chunks;
                const auto lateral_start = std::chrono::steady_clock::now();
                const uint32_t modified = propagator.scatter_sky_light_region(cx, cy, cz);
                const double pass_ms = scene_ms_between(lateral_start,
                                                        std::chrono::steady_clock::now());
                report.lateral_ms += pass_ms;
                bounds.light_ms += pass_ms;
                if (modified != 0) ++report.lateral_changed;
            }
        }
    }
}

} // namespace detail
} // namespace vk1
