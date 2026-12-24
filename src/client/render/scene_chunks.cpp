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
// Every pass the world runs is here, including the sideways light settle: it reads
// neighbours through a `ChunkMap`, so the region is held in that map rather than in
// a vector of the same chunks. That is also the first place V1 stores its world the
// way the game does instead of keeping a second copy of it.

#include "src/client/render/vk_scene.hpp"
#include "core/chunk_map.hpp"
#include "lighting/light_propagator.hpp"
#include "mesh/chunk_render_data.hpp"
#include <memory>

#include "src/client/render/vk_render_device.hpp"

#include "src/client/render/vk_blocks.hpp"
#include "src/client/render/vk_worldgen.hpp"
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
constexpr int32_t kChunkYFirst = 16;
constexpr int32_t kChunkYLast = 19;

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

// Milliseconds between two readings, the same `duration<double, milli>` idiom the
// whole-region total below uses.
double ms_between(std::chrono::steady_clock::time_point from,
                  std::chrono::steady_clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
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
    // each through its loader (src/client/render/vk_blocks.hpp, src/client/render/vk_worldgen.hpp).
    detail::load_block_table();
    ChunkGenerator generator = detail::make_generator();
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
    const int32_t layers = kChunkYLast - kChunkYFirst + 1;
    // The region is held in the core's own `ChunkMap` rather than a vector, because
    // the sideways sky settle is the game's pass and it reaches for neighbours
    // through a map (`sky_propagate_add_locked` -> `chunk_map->get_chunk_data_fast`).
    // A map is also what the world streams into, so this is the storage the game
    // uses: the first place V1 stops keeping a second copy of something.
    ChunkMap map;
    map.reserve(static_cast<size_t>(kColumns) * static_cast<size_t>(kColumns)
                * static_cast<size_t>(layers));
    size_t held_bytes = 0;

    const auto inside = [&](int32_t cx, int32_t cy, int32_t cz) {
        return cx >= 0 && cx < kColumns && cz >= 0 && cz < kColumns && cy >= kChunkYFirst
               && cy <= kChunkYLast;
    };
    // Out of the region is `nullptr`, never a lookup the map would answer: a chunk
    // V1 did not generate must not be meshed against, and the mesh pass depends on
    // that to keep the outer wall honest.
    const auto at = [&](int32_t cx, int32_t cy, int32_t cz) -> ChunkData* {
        if (!inside(cx, cy, cz)) return nullptr;
        return map.get_chunk_data(cx, cy, cz);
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
    for (int32_t cy = kChunkYFirst; cy <= kChunkYLast; ++cy) {
        for (int32_t cz = 0; cz < kColumns; ++cz) {
            for (int32_t cx = 0; cx < kColumns; ++cx) {
                ChunkData& chunk = *create(cx, cy, cz);
                ++bounds.chunks;

                auto stage_start = std::chrono::steady_clock::now();
                generator.generate_chunk(chunk, cx, cy, cz, nullptr, false);
                auto stage_end = std::chrono::steady_clock::now();
                bounds.generate_ms += ms_between(stage_start, stage_end);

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
                bounds.light_ms += ms_between(stage_start, stage_end);
            }
        }
    }

    // Pass two: sky light, top-down, every chunk handed the region's own chunk
    // above it.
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
    // (`chunk_world.cpp`, `scatter_sky_light_region`), which is pass three below: it
    // runs after every chunk's columns are done, because it reads its neighbours.
    //
    // The boundary is the real one: the world's generate path passes the chunk above
    // (`chunk_world_generate.cpp`) and so does this, top-down, with only the region's
    // top layer left assuming open sky -- which the run reports rather than hiding.
    //
    // Cost warning: a chunk with a real chunk above is always scanned, so this pays
    // the full 32,768 cells; the world's worker usually takes the `nullptr` early-out
    // and starts each column at 15, so V1's number is the thorough end of that range.
    int32_t light_open_sky_boundary = 0;
    int32_t light_filled_sky = 0;
    int32_t light_filled_dark = 0;
    int32_t light_scanned = 0;
    double light_pass_ms = 0.0;
    for (int32_t cy = kChunkYLast; cy >= kChunkYFirst; --cy) {
        for (int32_t cz = 0; cz < kColumns; ++cz) {
            for (int32_t cx = 0; cx < kColumns; ++cx) {
                ChunkData& chunk = *at(cx, cy, cz);
                const ChunkData* above = at(cx, cy + 1, cz);
                if (above == nullptr) ++light_open_sky_boundary;
                // Which early-out the pass will take, counted by the same
                // conditions it decides with: an all-air chunk under open sky is
                // filled with 15 wholesale, a fully solid one under open sky with
                // 0, and anything else is scanned column by column. A chunk with a
                // real chunk above is always scanned, because that chunk's bottom
                // light can shade this one's top layer.
                if (chunk.is_all_air() && above == nullptr) {
                    ++light_filled_sky;
                } else if (above == nullptr && chunk.fully_solid()) {
                    ++light_filled_dark;
                } else {
                    ++light_scanned;
                }
                const auto light_start = std::chrono::steady_clock::now();
                chunk.propagate_sky_light(above);
                const auto light_end = std::chrono::steady_clock::now();
                const double pass_ms = ms_between(light_start, light_end);
                light_pass_ms += pass_ms;
                bounds.light_ms += pass_ms;
            }
        }
    }

    // Pass three: the sideways settle the world runs as each chunk is installed. The
    // column pass leaves every cell that is not under open sky at zero, so without
    // this a cell beside a cliff edge stays dark however much sky is next to it.
    //
    // The public form, which takes its own 3x3x3 band lock and marks meshes through
    // `LightRemeshTarget`; nothing is meshed yet, so the target below is a no-op. The
    // `_locked` form with a hand-built grid was tried first and segfaulted on the
    // first chunk with shade, because the BFS under it still asks the map.
    class NoRemeshTarget final : public LightRemeshTarget {
    public:
        void mark_chunk_dirty_for_light(int32_t, int32_t, int32_t) override {}
        void mark_chunks_dirty_for_light(int32_t, int32_t, int32_t) override {}
    } no_remesh;

    LightPropagator propagator;
    propagator.set_chunk_map(&map);
    propagator.set_mesh_manager(&no_remesh);
    int32_t shaded_chunks = 0;
    int32_t lateral_changed = 0;
    double lateral_ms = 0.0;
    for (int32_t cy = kChunkYFirst; cy <= kChunkYLast; ++cy) {
        for (int32_t cz = 0; cz < kColumns; ++cz) {
            for (int32_t cx = 0; cx < kColumns; ++cx) {
                if (!at(cx, cy, cz)->has_sky_shade()) continue;
                ++shaded_chunks;
                const auto lateral_start = std::chrono::steady_clock::now();
                const uint32_t modified = propagator.scatter_sky_light_region(cx, cy, cz);
                const double pass_ms = ms_between(lateral_start, std::chrono::steady_clock::now());
                lateral_ms += pass_ms;
                bounds.light_ms += pass_ms;
                if (modified != 0) ++lateral_changed;
            }
        }
    }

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
    for (int32_t cy = kChunkYFirst; cy <= kChunkYLast; ++cy) {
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
                bounds.mesh_ms += ms_between(stage_start, stage_end);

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
                bounds.upload_ms += ms_between(stage_start, stage_end);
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
        bounds.upload_ms += ms_between(flush_start, std::chrono::steady_clock::now());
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
