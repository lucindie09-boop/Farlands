// MeshManager's dirty-queue semantics with no engine and no device.
//
// The manager now links into run_tests through farlands_core, so its marking
// rules are pinned directly instead of through the light propagator's seam:
// a light mark skips an all-air chunk (no geometry for light to move), honours
// the modified mask a region pass reports, and a plain dirty always queues.

#include "doctest.h"

#include "chunk_map_fixture.hpp"
#include "core/block_types.hpp"
#include "core/chunk_map.hpp"
#include "lighting/block_light_region.hpp"
#include "mesh/mesh_manager.hpp"

#include <cstdint>

using namespace VoxelEngine;

TEST_CASE("MeshManager light marks skip all-air chunks and respect the mask") {
    BlockRegistry::get_instance().initialize_default_blocks();

    ChunkMap map;
    chunktest::insert_floor_chunk(map, 0, 0, 0);
    chunktest::insert_floor_chunk(map, 1, 0, 0);
    chunktest::insert_floor_chunk(map, 0, 0, 1);
    chunktest::insert_chunk(map, 2, 0, 0, [](ChunkData&) {});

    MeshManager manager;
    manager.set_chunk_map(&map);

    // A single-chunk light mark dirties that chunk and bumps its version.
    ChunkRenderData* centre = map.get_chunk_render_data(0, 0, 0);
    REQUIRE(centre != nullptr);
    const uint32_t version_before = centre->mesh_version;
    manager.mark_chunk_dirty_for_light(0, 0, 0);
    CHECK(centre->is_mesh_dirty);
    CHECK(centre->mesh_version == version_before + 1);

    // An all-air chunk has nothing for the light to move: the mark is dropped
    // before it can queue a rebuild that would find no geometry.
    centre->is_mesh_dirty = false;
    ChunkRenderData* air = map.get_chunk_render_data(2, 0, 0);
    REQUIRE(air != nullptr);
    manager.mark_chunk_dirty_for_light(2, 0, 0);
    CHECK_FALSE(air->is_mesh_dirty);

    // A region pass marks only the mask's slots: here just the +x neighbour.
    centre->is_mesh_dirty = false;
    ChunkRenderData* neighbour = map.get_chunk_render_data(1, 0, 0);
    ChunkRenderData* other = map.get_chunk_render_data(0, 0, 1);
    REQUIRE(neighbour != nullptr);
    REQUIRE(other != nullptr);
    neighbour->is_mesh_dirty = false;
    other->is_mesh_dirty = false;
    manager.mark_light_modified_chunks(0, 0, 0, BlockLightRegion::slot_bit(1, 0, 0));
    CHECK(neighbour->is_mesh_dirty);
    CHECK_FALSE(centre->is_mesh_dirty);
    CHECK_FALSE(other->is_mesh_dirty);
}

TEST_CASE("MeshManager queue_dirty_chunk marks the chunk and reports pending work") {
    BlockRegistry::get_instance().initialize_default_blocks();

    ChunkMap map;
    chunktest::insert_floor_chunk(map, 0, 0, 0);

    MeshManager manager;
    manager.set_chunk_map(&map);
    CHECK_FALSE(manager.has_pending_mesh_work());

    manager.queue_dirty_chunk(0, 0, 0);

    ChunkRenderData* rd = map.get_chunk_render_data(0, 0, 0);
    REQUIRE(rd != nullptr);
    CHECK(rd->is_mesh_dirty);
    CHECK((manager.pending_mesh_reasons() & MeshManager::kPendingQueue) != 0);
}
