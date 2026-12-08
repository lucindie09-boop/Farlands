// The render seam's own contract, tested with no engine.
//
// This is the first thing the stub buys: the interface frees handles explicitly,
// so nothing runs a destructor for a forgotten one, and the only way to know a
// drop path did not leak is to count. Every case below therefore ends by asking
// the device how many handles are still live.
//
// It also pins the two rules a backend is allowed to rely on: a stale handle
// (same slot, older generation) is dead, and a destroyed slot can be handed out
// again without reviving the old handle.

#include <doctest.h>

#include "render/render_device_stub.hpp"

using namespace VoxelEngine::render;

TEST_CASE("render device: creating a drawable and a mesh makes them live") {
    RecordingRenderDevice device;
    CHECK(device.no_live_handles());

    const MeshHandle mesh = device.create_mesh();
    const DrawableHandle drawable = device.create_drawable();

    CHECK(mesh.is_valid());
    CHECK(drawable.is_valid());
    CHECK(device.mesh_alive(mesh));
    CHECK(device.drawable_alive(drawable));
    CHECK(device.live_meshes() == 1);
    CHECK(device.live_drawables() == 1);
    CHECK_FALSE(device.no_live_handles());

    device.destroy_drawable(drawable);
    device.destroy_mesh(mesh);

    CHECK(device.live_meshes() == 0);
    CHECK(device.live_drawables() == 0);
    CHECK(device.no_live_handles());
}

TEST_CASE("render device: a freed slot is reused, and the old handle stays dead") {
    RecordingRenderDevice device;
    const MeshHandle first = device.create_mesh();
    device.destroy_mesh(first);
    CHECK(device.live_meshes() == 0);

    const MeshHandle second = device.create_mesh();
    CHECK(second.index == first.index);  // the slot came back
    CHECK_FALSE(second == first);        // but not the same handle
    CHECK_FALSE(device.mesh_alive(first));
    CHECK(device.mesh_alive(second));
    CHECK(device.live_meshes() == 1);

    // A second free of the stale handle is a no-op, not a double free: the
    // generation no longer matches, so it cannot free the new owner's mesh.
    device.destroy_mesh(first);
    CHECK(device.mesh_alive(second));
    CHECK(device.live_meshes() == 1);

    device.destroy_mesh(second);
    CHECK(device.no_live_handles());
}

TEST_CASE("render device: the chunk surface is four streams totalling 24 bytes") {
    // The number the vertex compression work bought (-40% VRAM). If a stream is
    // added or resized, this fails before anything renders wrong.
    uint32_t total = 0;
    for (uint32_t i = 0; i < kChunkStreamCount; ++i) {
        total += kChunkStreamStrides[i];
    }
    CHECK(total == kChunkVertexBytes);
    CHECK(kChunkStreamCount == 4);

    // And the description the adapter builds from four arrays names them all,
    // with the index stream carried separately.
    VertexStream streams[kChunkStreamCount];
    const SurfaceView view = make_chunk_surface(streams, nullptr, nullptr, nullptr, nullptr, 7,
                                                nullptr, 9, IndexFormat::kUint16);
    CHECK(view.stream_count == kChunkStreamCount);
    CHECK(view.index_count == 9);
    CHECK(view.index_format == IndexFormat::kUint16);
    CHECK(streams[0].count == 7);
    CHECK(streams[0].stride == 12);
    CHECK(streams[3].stride == 4);
}

TEST_CASE("render device: the far field's surface is four float streams and no index") {
    // The LOD surface is NOT the chunk one: its colour is interpolated across a tile
    // and cannot be quantised, it has a second UV set, and its tiles are already
    // triangle soup so there is nothing to index. Pinned here because the Godot
    // adapter has to map all of that onto the engine's own arrays.
    uint32_t total = 0;
    for (uint32_t i = 0; i < kLodStreamCount; ++i) {
        total += kLodStreamStrides[i];
    }
    CHECK(total == kLodVertexBytes);
    CHECK(kLodStreamCount == 4);

    float positions[3] = {1.0f, 2.0f, 3.0f};
    float colors[4] = {0.5f, 0.5f, 0.5f, 0.25f};
    float uv[2] = {0.0f, 0.0f};
    float uv2[2] = {3.0f, 1.0f};
    VertexStream streams[kLodStreamCount];
    const SurfaceView view = make_lod_surface(streams, positions, colors, uv, uv2, 1);
    CHECK(view.stream_count == kLodStreamCount);
    CHECK(view.index_count == 0);
    CHECK(view.index_bytes == nullptr);
    // Compression is the SURFACE's choice, and this one says no.
    CHECK_FALSE(view.compress_attributes);
    CHECK(streams[0].format == AttributeFormat::kFloat32x3);
    CHECK(streams[0].stride == 12);
    CHECK(streams[1].format == AttributeFormat::kFloat32x4);
    CHECK(streams[1].usage == AttributeUsage::kColor);
    CHECK(streams[2].usage == AttributeUsage::kUv);
    CHECK(streams[3].usage == AttributeUsage::kUv2);
    CHECK(streams[3].stride == 8);

    // The chunk surface is the other way round: its mesher already quantised every
    // attribute into the bytes it hands over, so it keeps the engine's compression
    // flag and dropping it would change what the chunk path uploads.
    VertexStream chunk[kChunkStreamCount];
    const SurfaceView chunk_view = make_chunk_surface(chunk, nullptr, nullptr, nullptr, nullptr, 0,
                                                      nullptr, 0, IndexFormat::kUint32);
    CHECK(chunk_view.compress_attributes);
}

TEST_CASE("render device: bind, hide, submit and free in the order a drop path uses") {
    RecordingRenderDevice device;
    const MeshHandle mesh = device.create_mesh();
    const DrawableHandle drawable = device.create_drawable();

    device.set_drawable_mesh(drawable, mesh);
    device.set_drawable_visible(drawable, true);
    device.set_drawable_visible(drawable, false);
    device.flush();

    CHECK(device.count(StubOp::kSetDrawableMesh) == 1);
    CHECK(device.count(StubOp::kSetDrawableVisible) == 2);
    CHECK(device.count(StubOp::kFlush) == 1);

    // Rebind before destroy: the drawable stops referring to the mesh first, so
    // destroying it never leaves an instance pointing at a freed base.
    device.destroy_drawable(drawable);
    device.destroy_mesh(mesh);
    CHECK(device.no_live_handles());

    // The log records the order, which is what a release-path regression shows up
    // in: drawable before mesh, every time.
    const auto& calls = device.calls();
    CHECK(calls.size() >= 2);
    if (calls.size() >= 2) {
        CHECK(calls[calls.size() - 2].op == StubOp::kDestroyDrawable);
        CHECK(calls[calls.size() - 1].op == StubOp::kDestroyMesh);
    }
}
