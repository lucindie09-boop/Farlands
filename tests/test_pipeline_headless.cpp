// The whole render pipeline, end to end, with no engine in the link.
//
// Every other test in this tree pins one stage: the generator's density field,
// the sky-light walk, a mesher case, the device's own contract. None of them says
// the five stages still fit together -- that what the generator writes is what
// the light pass reads, that the light bytes reach the surface the mesher packs,
// and that a built surface is something the render device accepts. That is a
// question about the JOINTS between the stages, and it only shows up when one of
// them changes the shape of its output.
//
// It is also the only place the pipeline's cost can be seen outside the game:
// wall-clock numbers for generate, light, mesh and upload over a fixed region,
// printed to the log with a `[pipeline]` prefix. The numbers are REPORTED, never
// asserted -- a threshold on a shared machine is flakiness with a schedule, and
// the reason to read them is the relative shape (mesh dwarfing upload, or light
// dwarfing mesh), which a fixed number would not catch either. The assertions
// below are structural and deterministic: counts add up, the byte sizes are the
// layout's own arithmetic, and every handle comes back.
//
// Determinism: `ChunkGenerator`'s default `TerrainParams` reads no file and
// carries its own seeds, so the region generated here is the same region every
// run, on every machine.

#include <doctest.h>

#include <chrono>
#include <cstdint>
#include <cstdio>

#include "core/block_types.hpp"
#include "core/chunk_coords.hpp"
#include "core/chunk_data.hpp"
#include "mesh/mesh_builder.hpp"
#include "mesh/mesh_streams.hpp"
#include "render/render_device.hpp"
#include "render/render_device_stub.hpp"
#include "worldgen/chunk_generator.hpp"

using namespace VoxelEngine;

namespace {

// A 3x3 column region three chunk layers deep, at the heights the density tests
// use for the surface (world y 160..256). Small enough to stay a correctness test
// with numbers attached rather than a benchmark: 27 chunks, not the 294 the
// density sweep generates.
constexpr int32_t kColumnsXZ = 3;
constexpr int32_t kChunkYFirst = 5;
constexpr int32_t kChunkYLast = 7;

double ms_since(std::chrono::steady_clock::time_point start) {
    const auto elapsed = std::chrono::steady_clock::now() - start;
    return std::chrono::duration<double, std::milli>(elapsed).count();
}

// Identity rotation at `origin`, column-major, which is the form the device takes
// (see render_device.hpp's set_drawable_transform).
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

} // namespace

TEST_CASE("pipeline: generate, light, mesh and upload a region with no engine") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkGenerator generator; // default TerrainParams: seeded, reads no file
    render::RecordingRenderDevice device;
    MeshBuilder builder;

    int32_t chunks = 0;
    int32_t with_geometry = 0;
    int32_t empty_chunks = 0;
    uint32_t surfaces_added = 0;
    uint64_t vertices_total = 0;
    uint64_t indices_total = 0;
    uint64_t stream_bytes_total = 0;
    double generate_ms = 0.0;
    double light_ms = 0.0;
    double mesh_ms = 0.0;
    double upload_ms = 0.0;

    for (int32_t cy = kChunkYFirst; cy <= kChunkYLast; ++cy) {
        for (int32_t cz = 0; cz < kColumnsXZ; ++cz) {
            for (int32_t cx = 0; cx < kColumnsXZ; ++cx) {
                ++chunks;

                // A fresh chunk per position: generation fills what its column
                // needs, and a reused buffer would carry the previous chunk's
                // blocks into this one.
                ChunkData chunk;
                auto start = std::chrono::steady_clock::now();
                generator.generate_chunk(chunk, cx, cy, cz, nullptr, false);
                chunk.compute_section_flags();
                chunk.compute_fully_solid();
                generate_ms += ms_since(start);

                // The same install pass the world runs after generation: each
                // chunk walks its own columns, which is enough for a region with
                // no overhanging neighbour above it.
                start = std::chrono::steady_clock::now();
                chunk.propagate_sky_light(nullptr);
                light_ms += ms_since(start);

                start = std::chrono::steady_clock::now();
                builder.build_mesh(chunk);
                const ChunkSurfaceStreams solid =
                    pack_chunk_streams(builder.get_vertices(), builder.get_indices());
                const ChunkSurfaceStreams water =
                    pack_chunk_streams(builder.get_water_vertices(), builder.get_water_indices());
                mesh_ms += ms_since(start);

                vertices_total += solid.vertex_count() + water.vertex_count();
                indices_total += solid.index_count() + water.index_count();
                stream_bytes_total += solid.byte_size() + water.byte_size();

                // The rule the upload path relies on: a chunk with no geometry
                // is not uploaded at all, rather than uploaded empty.
                if (solid.empty() && water.empty()) {
                    ++empty_chunks;
                    continue;
                }
                ++with_geometry;

                start = std::chrono::steady_clock::now();
                const render::MeshHandle mesh = device.create_mesh();
                render::VertexStream streams[render::kChunkStreamCount];
                uint32_t surfaces_here = 0;

                if (!solid.empty()) {
                    const render::SurfaceView view = solid.surface(streams);
                    CHECK(view.stream_count == render::kChunkStreamCount);
                    CHECK(view.index_count == solid.index_count());
                    CHECK(view.index_format == render::IndexFormat::kUint32);
                    CHECK(streams[0].count == solid.vertex_count());
                    CHECK(streams[0].stride == render::kChunkStreamStrides[0]);
                    CHECK(device.add_surface(mesh, view) == surfaces_here);
                    ++surfaces_here;
                }
                if (!water.empty()) {
                    const render::SurfaceView view = water.surface(streams);
                    CHECK(view.stream_count == render::kChunkStreamCount);
                    CHECK(view.index_count == water.index_count());
                    CHECK(device.add_surface(mesh, view) == surfaces_here);
                    ++surfaces_here;
                }
                surfaces_added += surfaces_here;
                CHECK(device.surface_count(mesh) == surfaces_here);

                const render::DrawableHandle drawable = device.create_drawable();
                float transform[16];
                transform_at(transform, static_cast<float>(cx * CHUNK_WIDTH),
                             static_cast<float>(cy * CHUNK_HEIGHT),
                             static_cast<float>(cz * CHUNK_DEPTH));
                device.set_drawable_mesh(drawable, mesh);
                device.set_drawable_transform(drawable, transform);
                device.set_drawable_visible(drawable, true);

                // Released in the order the mesh manager releases: the drawable
                // first, so the mesh it refers to is not left dangling.
                device.destroy_drawable(drawable);
                device.destroy_mesh(mesh);
                upload_ms += ms_since(start);
            }
        }
    }

    const double accounted_ms = generate_ms + light_ms + mesh_ms + upload_ms;
    const double chunks_per_s = accounted_ms > 0.0 ? chunks * 1000.0 / accounted_ms : 0.0;
    const double vertices_per_s =
        accounted_ms > 0.0 ? static_cast<double>(vertices_total) * 1000.0 / accounted_ms : 0.0;
    std::printf(
        "[pipeline] %d chunks (%d with geometry, %d empty): %.1f chunks/s, %.0f vertices/s, "
        "%u surfaces\n",
        chunks, with_geometry, empty_chunks, chunks_per_s, vertices_per_s, surfaces_added);
    std::printf("[pipeline] %llu vertices, %llu indices, %llu stream bytes (%.1f KiB)\n",
                static_cast<unsigned long long>(vertices_total),
                static_cast<unsigned long long>(indices_total),
                static_cast<unsigned long long>(stream_bytes_total),
                static_cast<double>(stream_bytes_total) / 1024.0);
    std::printf(
        "[pipeline] phases: generate %.1f ms, light %.1f ms, mesh+pack %.1f ms, upload %.1f ms "
        "(total %.1f ms)\n",
        generate_ms, light_ms, mesh_ms, upload_ms, accounted_ms);

    // Structure, not speed. The region is fixed and seeded, so these hold.
    CHECK(chunks == kColumnsXZ * kColumnsXZ * (kChunkYLast - kChunkYFirst + 1));
    CHECK(with_geometry > 0);
    CHECK(empty_chunks + with_geometry == chunks);
    CHECK(surfaces_added >= static_cast<uint32_t>(with_geometry)); // at least the solid surface
    CHECK(vertices_total > 0);
    CHECK(indices_total > 0);

    // The byte total is the layout's own arithmetic: four streams of
    // kChunkVertexBytes per vertex plus one uint32 per index. If a stream is
    // resized, the documented per-vertex size and what the mesher packs disagree
    // here rather than in a frame-time regression.
    CHECK(stream_bytes_total ==
          vertices_total * static_cast<uint64_t>(render::kChunkVertexBytes) +
              indices_total * static_cast<uint64_t>(sizeof(uint32_t)));

    // Every surface that was handed over really was a four-stream chunk surface.
    CHECK(device.count(render::StubOp::kAddSurface) == surfaces_added);
    const render::StubCall* last_surface = device.last(render::StubOp::kAddSurface);
    CHECK(last_surface != nullptr);
    if (last_surface != nullptr) {
        CHECK(last_surface->attribute_count == render::kChunkStreamCount);
        CHECK(last_surface->vertex_stride == render::kChunkStreamStrides[0]);
        CHECK(last_surface->vertex_count > 0);
        CHECK(last_surface->index_count > 0);
    }

    // The seam frees explicitly, so nothing else would notice a forgotten handle.
    CHECK(device.live_meshes() == 0);
    CHECK(device.live_drawables() == 0);
    CHECK(device.no_live_handles());
}

TEST_CASE("pipeline: a chunk with no geometry reaches the device as nothing") {
    BlockRegistry::get_instance().initialize_default_blocks();
    render::RecordingRenderDevice device;
    MeshBuilder builder;

    // A chunk of open air: the mesher emits no faces, so the CPU side is empty
    // and an upload is skipped. This is the all-air branch of the mesh manager
    // without the mesh manager.
    ChunkData chunk;
    chunk.fill_blocks(BlockIDs::AIR);
    chunk.compute_section_flags();
    chunk.compute_fully_solid();
    chunk.propagate_sky_light(nullptr);

    builder.build_mesh(chunk);
    const ChunkSurfaceStreams solid = pack_chunk_streams(builder.get_vertices(), builder.get_indices());
    const ChunkSurfaceStreams water =
        pack_chunk_streams(builder.get_water_vertices(), builder.get_water_indices());

    CHECK(solid.empty());
    CHECK(water.empty());
    CHECK(solid.vertex_count() == 0);
    CHECK(solid.index_count() == 0);
    CHECK(solid.byte_size() == 0);

    // An empty surface answers an empty view rather than one pointing at nothing.
    render::VertexStream streams[render::kChunkStreamCount];
    const render::SurfaceView view = solid.surface(streams);
    CHECK(view.streams == nullptr);
    CHECK(view.stream_count == 0);
    CHECK(view.index_count == 0);

    // Nothing was created or uploaded for it.
    CHECK(device.calls().empty());
    CHECK(device.no_live_handles());
}
