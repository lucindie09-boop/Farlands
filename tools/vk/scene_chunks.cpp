// The chunk half of the V1 driver: generate, light, mesh, upload. It is the same
// five stages tests/test_pipeline_headless.cpp walks, with a device that draws
// instead of one that counts, and it runs once before the loop because V1 has no
// streaming.
//
// What a reader should know about faithfulness: the terrain and the meshes are
// the game's own, the light is the game's sky-light pass, and the upload goes
// through the same `render::RenderDevice` calls the chunk path makes. Nothing
// here is a stand-in for engine data.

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

namespace vk1 {
namespace detail {
namespace {

using namespace VoxelEngine;

// Four columns on a side by default, five chunk layers. The headless pipeline test
// generates a 3x3 column region; this is one column wider so the camera has
// somewhere to fly before it leaves the built region, and the vertical span covers
// the heights that test found terrain at (world y 160..320). `--chunks N` widens
// it, which is how a near-real-render-distance load is measured; 32 is a sensible
// ceiling for a one-shot build that uploads every surface before the loop.
constexpr int32_t kDefaultColumns = 4;
constexpr int32_t kMaxColumns = 32;
constexpr int32_t kChunkYFirst = 5;
constexpr int32_t kChunkYLast = 9;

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

    SceneBounds bounds;
    for (int32_t cy = kChunkYFirst; cy <= kChunkYLast; ++cy) {
        for (int32_t cz = 0; cz < kColumns; ++cz) {
            for (int32_t cx = 0; cx < kColumns; ++cx) {
                ++bounds.chunks;

                // A fresh chunk per position: generation fills what its column
                // needs, and a reused buffer would carry the previous chunk's
                // blocks into this one. Only the generator is timed as generation:
                // the passes below are the install work the world runs afterwards
                // and are timed as light.
                ChunkData chunk;
                auto stage_start = std::chrono::steady_clock::now();
                generator.generate_chunk(chunk, cx, cy, cz, nullptr, false);
                auto stage_end = std::chrono::steady_clock::now();
                bounds.generate_ms += ms_between(stage_start, stage_end);

                stage_start = stage_end;
                chunk.compute_section_flags();
                chunk.compute_fully_solid();
                // The install pass the world runs after generation, for one chunk
                // with nothing above it.
                chunk.propagate_sky_light(nullptr);
                // A read of the chunk for the camera's start height, not GPU work;
                // it is charged here because it is part of the same install pass.
                note_highest_solid(chunk, cy, bounds);
                stage_end = std::chrono::steady_clock::now();
                bounds.light_ms += ms_between(stage_start, stage_end);

                // The mesher and the stream packing: the part the game also pays
                // per chunk, and the reason this number is worth separating.
                stage_start = stage_end;
                builder.build_mesh(chunk);
                ChunkSurfaceStreams solid =
                    pack_chunk_streams(builder.get_vertices(), builder.get_indices());
                ChunkSurfaceStreams water = pack_chunk_streams(builder.get_water_vertices(),
                                                               builder.get_water_indices());
                stage_end = std::chrono::steady_clock::now();
                bounds.mesh_ms += ms_between(stage_start, stage_end);

                // The rule the upload path relies on: a chunk with no geometry is
                // not uploaded at all, rather than uploaded empty.
                if (solid.empty() && water.empty()) continue;
                ++bounds.chunks_with_geometry;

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
    return bounds;
}

} // namespace detail
} // namespace vk1
