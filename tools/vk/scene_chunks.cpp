// The chunk half of the V1 driver: generate, light, mesh, upload. It is the same
// stages tests/test_pipeline_headless.cpp walks, with a device that draws instead
// of one that counts, and it runs once before the loop because V1 has no
// streaming.
//
// What a reader should know about faithfulness: the terrain and the meshes are
// the game's own, the light is the game's sky-light pass, and the upload goes
// through the same `render::RenderDevice` calls the chunk path makes. Nothing
// here is a stand-in for engine data.
//
// The build is three passes, not one loop, because a chunk has to see its
// neighbours: the game's worker hands the mesher up to 26 of them
// (mesh_manager_worker.cpp), and a chunk meshed alone treats every missing
// neighbour as air and emits a wall of faces on all six borders. So the region is
// generated in full first, then each chunk is meshed against the chunks that
// exist. A neighbour OUTSIDE the region is still `nullptr`: V1 has no streaming,
// so the region's own outer wall is real and its triangles are in these numbers.

#include "tools/vk/vk_scene.hpp"

#include "tools/vk/vk_render_device.hpp"

#include "core/block_types.hpp"
#include "core/chunk_coords.hpp"
#include "core/chunk_data.hpp"
#include "mesh/mesh_builder.hpp"
#include "mesh/mesh_streams.hpp"
#include "render/render_device.hpp"
#include "worldgen/chunk_generator.hpp"

#include <algorithm>
#include <chrono>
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

// Four chunk layers straddling the terrain surface, which the generator puts near
// world y 319: layers 8..11 are y 256..383, so the region holds solid chunks
// below the ground, chunks the surface cuts through, and air above it. The span
// used to be 5..9 (y 160..319), which is entirely underground -- every chunk was
// solid and every chunk reported the same triangle count, which is what gave the
// old numbers away.
constexpr int32_t kChunkYFirst = 8;
constexpr int32_t kChunkYLast = 11;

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

    // The same bootstrap the game does from data/block_definitions.json, minus the
    // file: V1 has no .pck and no Godot FileAccess, and the built-in table is the
    // seeded fallback the test binary compares against.
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkGenerator generator; // default TerrainParams: seeded, reads no file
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
    std::vector<ChunkData> region(
        static_cast<size_t>(kColumns) * static_cast<size_t>(kColumns) * static_cast<size_t>(layers));
    const auto at = [&](int32_t cx, int32_t cy, int32_t cz) -> ChunkData* {
        if (cx < 0 || cx >= kColumns || cz < 0 || cz >= kColumns) return nullptr;
        if (cy < kChunkYFirst || cy > kChunkYLast) return nullptr;
        const size_t index = (static_cast<size_t>(cy - kChunkYFirst) * kColumns + cz) * kColumns
                             + static_cast<size_t>(cx);
        return &region[index];
    };

    // Pass one: every chunk the region needs, generated and installed. Only the
    // generator is timed as generation; the install work the world runs afterwards
    // (section flags, fully-solid, the sky-light pass, the surface scan for the
    // camera) is timed as light.
    for (int32_t cy = kChunkYFirst; cy <= kChunkYLast; ++cy) {
        for (int32_t cz = 0; cz < kColumns; ++cz) {
            for (int32_t cx = 0; cx < kColumns; ++cx) {
                ChunkData& chunk = *at(cx, cy, cz);
                ++bounds.chunks;

                auto stage_start = std::chrono::steady_clock::now();
                generator.generate_chunk(chunk, cx, cy, cz, nullptr, false);
                auto stage_end = std::chrono::steady_clock::now();
                bounds.generate_ms += ms_between(stage_start, stage_end);

                stage_start = stage_end;
                chunk.compute_section_flags();
                chunk.compute_fully_solid();
                // The install pass the world runs after generation. It still gets
                // no world to spread light through, so sky light does not cross a
                // chunk border here; geometry is what this build is fixing.
                chunk.propagate_sky_light(nullptr);
                // A read of the chunk for the camera's start height, not GPU work;
                // it is charged here because it is part of the same install pass.
                note_highest_solid(chunk, cy, bounds);
                stage_end = std::chrono::steady_clock::now();
                bounds.light_ms += ms_between(stage_start, stage_end);
            }
        }
    }

    size_t held_bytes = 0;
    for (const ChunkData& chunk : region) held_bytes += chunk.memory_usage();

    int32_t empty_chunks = 0;
    int32_t counted_chunks = 0;
    int32_t triangles_min = std::numeric_limits<int32_t>::max();
    int32_t triangles_max = 0;
    int64_t triangles_total = 0;
    int64_t vertices_total = 0;
    int64_t indices_total = 0;

    // Pass two: mesh each chunk against its neighbours, then upload it. The 26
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
