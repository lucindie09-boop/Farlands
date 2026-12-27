// The chunk half of the V1 driver: generate, light, mesh, upload. It is the same
// stages tests/test_pipeline_headless.cpp walks, with a device that draws instead
// of one that counts, and it runs once before the loop because V1 has no
// streaming.
//
// What a reader should know about faithfulness: the terrain and the meshes are
// the game's own, the light is the game's sky-light pass run the way the world
// runs it, and the upload goes through the same `render::RenderDevice` calls the
// chunk path makes. Nothing here is a stand-in for engine data.
//
// The build is passes, not one loop, because a chunk has to see its neighbours:
// the game's worker hands the mesher up to 26 of them (mesh_manager_worker.cpp),
// and a chunk meshed alone treats every missing neighbour as air and emits a wall
// of faces on all six borders. So the region is generated in full first, lit
// top-down (a column's light arrives from the chunk above, so that chunk has to be
// lit first), then each chunk is meshed against the chunks that exist. A neighbour
// OUTSIDE the region is still `nullptr`: V1 has no streaming, so the region's own
// outer wall is real and its triangles are in these numbers.
//
// Every pass the world runs is here or in scene_chunks_light.cpp, including the
// sideways light settle: it reads neighbours through a `ChunkMap`, so the region
// is held in that map rather than in a vector of the same chunks. That is also
// the first place V1 stores its world the way the game does instead of keeping a
// second copy of it.

#include "src/client/render/vk_scene.hpp"
#include "src/client/render/scene_chunks_internal.hpp"
#include "core/chunk_map.hpp"
#include "mesh/chunk_render_data.hpp"
#include <memory>

#include "src/client/render/vk_render_device.hpp"

#include "core/block_table.hpp"
#include "world/worldgen_files.hpp"
#include "core/block_types.hpp"
#include "core/chunk_coords.hpp"
#include "core/chunk_data.hpp"
#include "mesh/mesh_builder.hpp"
#include "mesh/mesh_streams.hpp"
#include "render/render_device.hpp"
#include "worldgen/chunk_generator.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

using namespace VoxelEngine;

// Four columns on a side by default. The headless pipeline test generates a 3x3
// column region; this is one column wider so the camera has somewhere to fly
// before it leaves the built region. `--chunks N` widens it, which is how a
// near-real-render-distance load is measured; 32 is a sensible ceiling for a
// one-shot build that uploads every surface before the loop.
constexpr int32_t kDefaultColumns = 4;
constexpr int32_t kMaxColumns = 32;

// The chunk-Y span the region covers lives in scene_chunks_internal.hpp with
// the neighbour lookup and the light pass that share it
// (scene_chunks_light.cpp).

// Identity rotation at `origin`, column-major -- the form both
// `set_drawable_transform` and the push constant use.
void transform_at(float out[16], float x, float y, float z) {
    for (int i = 0; i < 16; ++i) out[i] = 0.0f;
    out[0] = 1.0f;
    out[5] = 1.0f;
    out[10] = 1.0f;
    out[15] = 1.0f;
    out[12] = x;
    out[13] = y;
    out[14] = z;
}

// The light bytes the mesher actually emitted, over every vertex it produced.
// `sky` is the a channel of the light stream; `lit` is what the fragment shader
// uses, `max(block_light.rgb, sky_light)`, so a vertex can be bright with a sky
// byte of 0 (a torch) or 0 with both 0 (a face inside the rock). The run prints
// both because they answer different questions: sky says whether the sky pass
// reached the cell, lit says whether the face will be black.
struct LightStats {
    uint64_t vertices = 0;
    uint64_t zero_sky = 0;
    uint64_t zero_lit = 0;
    int sky_min = 255;
    int sky_max = 0;
    double sky_sum = 0.0;
    int lit_min = 255;
    int lit_max = 0;
    double lit_sum = 0.0;
};

void accumulate_light(const std::vector<Vertex>& vertices, LightStats& stats) {
    for (const Vertex& v : vertices) {
        const int sky = v.sky_light;
        const int lit = std::max<int>(sky, std::max<int>(v.light_r, std::max<int>(v.light_g, v.light_b)));
        ++stats.vertices;
        stats.sky_min = std::min(stats.sky_min, sky);
        stats.sky_max = std::max(stats.sky_max, sky);
        stats.sky_sum += sky;
        stats.lit_min = std::min(stats.lit_min, lit);
        stats.lit_max = std::max(stats.lit_max, lit);
        stats.lit_sum += lit;
        if (sky == 0) ++stats.zero_sky;
        if (lit == 0) ++stats.zero_lit;
    }
}

// The highest solid block in one chunk, in world units. Scans from the top and
// stops at the first hit, so a chunk of air costs one layer and not 32 of them.
void note_highest_solid(const ChunkData& chunk, int32_t cy, SceneBounds& bounds) {
    for (int32_t y = CHUNK_HEIGHT - 1; y >= 0; --y) {
        for (int32_t z = 0; z < CHUNK_DEPTH; ++z) {
            for (int32_t x = 0; x < CHUNK_WIDTH; ++x) {
                if (chunk.get_block(x, y, z) == 0) continue;
                const float world_y = static_cast<float>(cy * CHUNK_HEIGHT + y);
                if (world_y > bounds.surface_y) bounds.surface_y = world_y;
                return;
            }
        }
    }
}

} // namespace

SceneBounds build_chunks(VulkanRenderDevice& device, int32_t columns) {
    const auto start = std::chrono::steady_clock::now();
    const int32_t kColumns = std::clamp(columns > 0 ? columns : kDefaultColumns, 1, kMaxColumns);

    // The game's own data: block_definitions, then terrain_config, biomes and vegetation,
    // each through its loader (core/block_table.hpp, world/worldgen_files.hpp).
    VoxelEngine::load_block_table();
    ChunkGenerator generator = VoxelEngine::make_generator();
    MeshBuilder builder;
    // Greedy meshing on, which is the game's setting everywhere except within 16
    // blocks of the player (`mesh_manager_rebuild.cpp`, kGreedyDisableBlockRadius):
    // near chunks are not merged so that an edit only re-emits a small region. V1
    // has no player and edits nothing, so every chunk here takes the merged form.
    // Without this the mesher emits one quad per block face and the triangle count
    // is an upper bound the game never pays.
    builder.set_greedy_enabled(true);

    SceneBounds bounds;

    // The whole region lives in memory at once, because the mesh pass needs a
    // neighbour's blocks after the generate pass is over. Slabs are laid out layer
    // by layer, so a chunk's 26 neighbours are a handful of additions away.
    const int32_t layers = kSceneChunkYLast - kSceneChunkYFirst + 1;
    // The region is held in the core's own `ChunkMap` rather than a vector, because
    // the sideways sky settle is the game's pass and it reaches for neighbours
    // through a map (`sky_propagate_add_locked` -> `chunk_map->get_chunk_data_fast`).
    // A map is also what the world streams into, so this is the storage the game
    // uses: the first place V1 stops keeping a second copy of something.
    ChunkMap map;
    map.reserve(static_cast<size_t>(kColumns) * static_cast<size_t>(kColumns)
                * static_cast<size_t>(layers));
    size_t held_bytes = 0;

    // The neighbour lookup is `scene_chunk_at` (scene_chunks_internal.hpp): out of
    // the region is `nullptr`, never a lookup the map would answer, so a chunk V1
    // did not generate is never meshed or lit against and the outer wall stays
    // honest.
    const auto at = [&](int32_t cx, int32_t cy, int32_t cz) -> ChunkData* {
        return scene_chunk_at(map, kColumns, cx, cy, cz);
    };
    // The same insertion the world's stream path uses (`chunk_world.cpp`): a chunk
    // reaches the map as the payload of a `ChunkRenderData`, which is why this is
    // two allocations and not one.
    const auto create = [&](int32_t cx, int32_t cy, int32_t cz) -> ChunkData* {
        auto render_data = std::make_unique<ChunkRenderData>();
        render_data->data = std::make_unique<ChunkData>();
        ChunkData* data = render_data->data.get();
        map.insert(map.get_chunk_key(cx, cy, cz), std::move(render_data));
        return data;
    };

    // Pass one: every chunk the region needs, generated and installed. Only the
    // generator is timed as generation; the install work the world runs afterwards
    // (section flags, fully-solid, the sky-light pass, the surface scan for the
    // camera) is timed as light.
    for (int32_t cy = kSceneChunkYFirst; cy <= kSceneChunkYLast; ++cy) {
        for (int32_t cz = 0; cz < kColumns; ++cz) {
            for (int32_t cx = 0; cx < kColumns; ++cx) {
                ChunkData& chunk = *create(cx, cy, cz);
                ++bounds.chunks;

                auto stage_start = std::chrono::steady_clock::now();
                generator.generate_chunk(chunk, cx, cy, cz, nullptr, false);
                auto stage_end = std::chrono::steady_clock::now();
                bounds.generate_ms += scene_ms_between(stage_start, stage_end);

                stage_start = stage_end;
                chunk.compute_section_flags();
                chunk.compute_fully_solid();
                // Light is not here: it needs the chunk above, which needs its own
                // light, so it is its own top-down pass below. `light_ms` covers
                // this install pass plus that one (see the stages line).
                // A read of the chunk for the camera's start height, not GPU work;
                // it is charged here because it is part of the same install pass.
                note_highest_solid(chunk, cy, bounds);
                held_bytes += chunk.memory_usage();
                stage_end = std::chrono::steady_clock::now();
                bounds.light_ms += scene_ms_between(stage_start, stage_end);
            }
        }
    }

    // Passes two and three: the light. The top-down sky column pass every chunk
    // takes, then the sideways settle only the shaded chunks take -- both moved
    // to scene_chunks_light.cpp with their reasoning, because a chunk's light
    // reads its neighbours through the same `ChunkMap` the mesh pass does.
    SceneLightReport light;
    light_region_chunks(map, kColumns, bounds, light);
    const int32_t light_open_sky_boundary = light.open_sky_boundary;
    const int32_t light_filled_sky = light.filled_sky;
    const int32_t light_filled_dark = light.filled_dark;
    const int32_t light_scanned = light.scanned;
    const double light_pass_ms = light.column_pass_ms;
    const int32_t shaded_chunks = light.shaded_chunks;
    const int32_t lateral_changed = light.lateral_changed;
    const double lateral_ms = light.lateral_ms;

    int32_t empty_chunks = 0;
    int32_t counted_chunks = 0;
    int32_t triangles_min = std::numeric_limits<int32_t>::max();
    int32_t triangles_max = 0;
    int64_t triangles_total = 0;
    int64_t vertices_total = 0;
    int64_t indices_total = 0;
    LightStats light_stats;

    // Pass four: mesh each chunk against its neighbours, then upload it. The 26
    // pointers are in the order `MeshBuilder::build_mesh` takes them, which is the
    // order mesh_manager_worker.cpp fills them in.
    for (int32_t cy = kSceneChunkYFirst; cy <= kSceneChunkYLast; ++cy) {
        for (int32_t cz = 0; cz < kColumns; ++cz) {
            for (int32_t cx = 0; cx < kColumns; ++cx) {
                const ChunkData& chunk = *at(cx, cy, cz);

                auto stage_start = std::chrono::steady_clock::now();
                builder.build_mesh(
                    chunk,
                    at(cx - 1, cy, cz),           // neg_x
                    at(cx + 1, cy, cz),           // pos_x
                    at(cx, cy - 1, cz),           // neg_y
                    at(cx, cy + 1, cz),           // pos_y
                    at(cx, cy, cz - 1),           // neg_z
                    at(cx, cy, cz + 1),           // pos_z
                    at(cx - 1, cy, cz - 1),       // neg_x_neg_z
                    at(cx - 1, cy, cz + 1),       // neg_x_pos_z
                    at(cx + 1, cy, cz - 1),       // pos_x_neg_z
                    at(cx + 1, cy, cz + 1),       // pos_x_pos_z
                    at(cx - 1, cy - 1, cz),       // neg_x_neg_y
                    at(cx + 1, cy - 1, cz),       // pos_x_neg_y
                    at(cx - 1, cy + 1, cz),       // neg_x_pos_y
                    at(cx + 1, cy + 1, cz),       // pos_x_pos_y
                    at(cx, cy - 1, cz - 1),       // neg_y_neg_z
                    at(cx, cy - 1, cz + 1),       // neg_y_pos_z
                    at(cx, cy + 1, cz - 1),       // pos_y_neg_z
                    at(cx, cy + 1, cz + 1),       // pos_y_pos_z
                    at(cx - 1, cy - 1, cz - 1),   // neg_x_neg_y_neg_z
                    at(cx + 1, cy - 1, cz - 1),   // pos_x_neg_y_neg_z
                    at(cx - 1, cy + 1, cz - 1),   // neg_x_pos_y_neg_z
                    at(cx + 1, cy + 1, cz - 1),   // pos_x_pos_y_neg_z
                    at(cx - 1, cy - 1, cz + 1),   // neg_x_neg_y_pos_z
                    at(cx + 1, cy - 1, cz + 1),   // pos_x_neg_y_pos_z
                    at(cx - 1, cy + 1, cz + 1),   // neg_x_pos_y_pos_z
                    at(cx + 1, cy + 1, cz + 1));  // pos_x_pos_y_pos_z
                ChunkSurfaceStreams solid =
                    pack_chunk_streams(builder.get_vertices(), builder.get_indices());
                ChunkSurfaceStreams water = pack_chunk_streams(builder.get_water_vertices(),
                                                               builder.get_water_indices());
                auto stage_end = std::chrono::steady_clock::now();
                bounds.mesh_ms += scene_ms_between(stage_start, stage_end);

                vertices_total += static_cast<int64_t>(builder.get_vertices().size()
                                                      + builder.get_water_vertices().size());
                indices_total += static_cast<int64_t>(builder.get_indices().size()
                                                     + builder.get_water_indices().size());
                accumulate_light(builder.get_vertices(), light_stats);
                accumulate_light(builder.get_water_vertices(), light_stats);

                // The rule the upload path relies on: a chunk with no geometry is
                // not uploaded at all, rather than uploaded empty.
                if (solid.empty() && water.empty()) {
                    ++empty_chunks;
                    continue;
                }
                ++bounds.chunks_with_geometry;

                const int32_t triangles = static_cast<int32_t>(
                    (builder.get_indices().size() + builder.get_water_indices().size()) / 3);
                ++counted_chunks;
                triangles_total += triangles;
                triangles_min = std::min(triangles_min, triangles);
                triangles_max = std::max(triangles_max, triangles);

                // The upload stage is the whole path -- create, add_surface,
                // create_drawable, transform, visible -- so that the four stages add
                // up to what the caller's clock sees.
                stage_start = stage_end;
                const render::MeshHandle mesh = device.create_mesh();
                render::VertexStream streams[render::kChunkStreamCount];
                if (!solid.empty()) {
                    device.add_surface(mesh, solid.surface(streams));
                    ++bounds.surfaces;
                }
                if (!water.empty()) {
                    device.add_surface(mesh, water.surface(streams));
                    ++bounds.surfaces;
                }

                const render::DrawableHandle drawable = device.create_drawable();
                float transform[16];
                transform_at(transform, static_cast<float>(cx * CHUNK_WIDTH),
                             static_cast<float>(cy * CHUNK_HEIGHT),
                             static_cast<float>(cz * CHUNK_DEPTH));
                device.set_drawable_mesh(drawable, mesh);
                device.set_drawable_transform(drawable, transform);
                device.set_drawable_visible(drawable, true);
                stage_end = std::chrono::steady_clock::now();
                bounds.upload_ms += scene_ms_between(stage_start, stage_end);
            }
        }
    }

    // One batch for the whole region: the copies were staged inside the loop above,
    // and this is the single submit that moves them. The wait comes just below, inside
    // the same clock, so this stage still means "the bytes are on the GPU" -- a stage
    // measured without it would look cheaper than the work it reports.
    {
        const auto flush_start = std::chrono::steady_clock::now();
        const bool flushed = device.flush_uploads();
        bounds.upload_ms += scene_ms_between(flush_start, std::chrono::steady_clock::now());
        if (!flushed) {
            std::fprintf(stderr, "[v1] upload batch failed, %u surfaces went nowhere\n",
                         device.failed_uploads());
        }
        device.wait_uploads();  // the stage's clock must include the transfer
    }

    bounds.columns = kColumns;
    bounds.centre_x = static_cast<float>(kColumns * CHUNK_WIDTH) * 0.5f;
    bounds.centre_z = static_cast<float>(kColumns * CHUNK_DEPTH) * 0.5f;
    const double elapsed_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
            .count();
    std::printf("[v1] built %d chunks (%d with geometry), %d surfaces in %.0f ms; "
                "highest solid y %.1f\n",
                bounds.chunks, bounds.chunks_with_geometry, bounds.surfaces, elapsed_ms,
                static_cast<double>(bounds.surface_y));
    std::printf("[v1] stages: generate %.0f ms, light %.0f ms, mesh %.0f ms, upload %.0f ms\n",
                bounds.generate_ms, bounds.light_ms, bounds.mesh_ms, bounds.upload_ms);
    // The light line answers "is the picture dark because of light, and if so
    // where". `install` is the whole stage in the line above (flags, fully-solid,
    // surface scan and both light passes); the next two numbers split it: the
    // column pass, which is the one that runs for every chunk, and the lateral
    // settle, which only runs for shaded ones. A chunk on the open-sky boundary had
    // no chunk above to read, so its columns started at 15.
    if (light_stats.vertices > 0) {
        const double vertices = static_cast<double>(light_stats.vertices);
        std::printf("[v1] light: install %.0f ms of which column pass %.0f ms, lateral %.0f ms "
                    "over %d shaded chunks (%d changed light); boundary %d chunks "
                    "assume open sky; paths %d filled 15, %d filled 0, %d scanned; "
                    "sky min %d avg %.1f max %d (zero %llu); "
                    "max(block,sky) min %d avg %.1f max %d (zero %llu) over %llu vertices\n",
                    bounds.light_ms, light_pass_ms, lateral_ms, shaded_chunks, lateral_changed,
                    light_open_sky_boundary, light_filled_sky, light_filled_dark, light_scanned,
                    light_stats.sky_min, light_stats.sky_sum / vertices, light_stats.sky_max,
                    static_cast<unsigned long long>(light_stats.zero_sky),
                    light_stats.lit_min, light_stats.lit_sum / vertices, light_stats.lit_max,
                    static_cast<unsigned long long>(light_stats.zero_lit),
                    static_cast<unsigned long long>(light_stats.vertices));
    } else {
        std::printf("[v1] light: no vertices to read; every chunk in the region was empty\n");
    }
    std::printf("[v1] region: %d chunks held at once, %.1f MB of palette storage\n",
                bounds.chunks, static_cast<double>(held_bytes) / (1024.0 * 1024.0));
    std::printf("[v1] mesh: %lld vertices, %lld indices, %lld triangles\n",
                static_cast<long long>(vertices_total), static_cast<long long>(indices_total),
                static_cast<long long>(indices_total / 3));
    if (counted_chunks > 0) {
        std::printf("[v1] triangles per chunk: min %d, avg %.0f, max %d over %d chunks; "
                    "%d chunks had no geometry\n",
                    triangles_min, static_cast<double>(triangles_total) / counted_chunks,
                    triangles_max, counted_chunks, empty_chunks);
    } else {
        std::printf("[v1] triangles per chunk: none, every chunk in the region was empty\n");
    }
    return bounds;
}

} // namespace detail
} // namespace vk1
