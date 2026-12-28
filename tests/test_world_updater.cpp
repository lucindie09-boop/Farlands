// WorldUpdater end to end with no engine and no window.
//
// The updater is the frame's conductor: it sweeps columns around the player,
// feeds ChunkWorld::generate_chunk, drains the completion install and budgets
// the mesh queues. It only ever ran inside the Vulkan client until src/world
// joined farlands_core. This test stands the whole stack up headless — world,
// scheduler, thread pool, mesh manager (no device), updater — and lets
// update() drive real frames until chunks are resident around the player.

#include "doctest.h"

#include "core/block_types.hpp"
#include "core/performance_timer.hpp"
#include "core/thread_pool.hpp"
#include "mesh/mesh_manager.hpp"
#include "world/chunk_world.hpp"
#include "world/world_updater.hpp"

#include <chrono>
#include <thread>

using namespace VoxelEngine;

TEST_CASE("WorldUpdater streams chunks around the player with no engine") {
    BlockRegistry::get_instance().initialize_default_blocks();

    // Declaration order is destruction order reversed: the pool must be
    // declared LAST so ~ThreadPool joins its workers while world, meshes and
    // updater are still alive. Workers hold `this` pointers into all three
    // (generation, light, mesh-build and prefetch tasks); if the pool
    // outlived them those tasks would dereference freed objects.
    ChunkWorld world;
    // Procedural terrain only: the default field cache would block generation
    // on a multi-minute region bake this test is not exercising.
    world.set_eroded_field_cache(nullptr);
    PerformanceTimer timer;
    MeshManager meshes;
    WorldUpdater updater;
    ThreadPool pool(2);

    world.set_thread_pool(&pool);
    meshes.set_chunk_map(world.get_chunk_map_ptr());
    meshes.set_chunk_scheduler(&world.get_scheduler());
    meshes.set_thread_pool(&pool);
    meshes.set_performance_timer(&timer);
    world.set_mesh_manager(&meshes);

    updater.set_chunk_world(&world);
    updater.set_mesh_manager(&meshes);
    updater.set_thread_pool(&pool);
    updater.set_performance_timer(&timer);
    updater.set_render_distance(2);
    // Above the surface band the sweep reads for this column.
    updater.set_player_position(farlands::Vec3{512.0f, 220.0f, 512.0f});

    world.increment_epoch();
    const uint64_t epoch = world.get_epoch();
    uint64_t chunks_processed = 0;

    // update() generates on the pool, installs through the completion drain and
    // budgets the mesh queues -- the same call the client makes every frame.
    // Poll until the player's column has resident chunks or the attempts run out.
    bool streamed = false;
    for (int i = 0; i < 8000 && !streamed; ++i) {
        updater.update(false, epoch, chunks_processed, 0.016);
        streamed = chunks_processed > 0 && world.has_loaded_chunk(16, 6, 16);
        if (!streamed) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    INFO("chunks_processed=", chunks_processed,
         " player_chunk=", updater.get_last_player_chunk_x(), ",",
         updater.get_last_player_chunk_y(), ",", updater.get_last_player_chunk_z());
    CHECK(streamed);
    CHECK(updater.get_last_player_chunk_x() == 16);
    CHECK(updater.get_last_player_chunk_z() == 16);
}
