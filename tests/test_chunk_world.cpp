// ChunkWorld end to end with no engine and no window.
//
// Until src/world joined farlands_core this path only ran inside the Vulkan
// client: generation went to the thread pool, the completion drain installed
// the chunk, and the light/dirty stages queued the follow-up work -- none of
// it reachable from run_tests, so the tests re-implemented the patterns
// instead of exercising them. This test drives the real thing: one generated
// chunk through ChunkScheduler, process_completed_chunks and the chunk map.

#include "doctest.h"

#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
#include "core/thread_pool.hpp"
#include "core/terrain_params.hpp"
#include "world/chunk_world.hpp"
#include "worldgen/biome_config.hpp"
#include "worldgen/vegetation_config.hpp"

#include <chrono>
#include <thread>

using namespace VoxelEngine;

TEST_CASE("ChunkWorld installs a generated chunk through the completion drain") {
    BlockRegistry::get_instance().initialize_default_blocks();

    ThreadPool pool(2);
    ChunkWorld world;
    // The default field cache bakes a ~2048-block region for minutes; this
    // test exercises the generation path, not the bake, so run procedural.
    world.set_eroded_field_cache(nullptr);
    world.set_thread_pool(&pool);

    world.increment_epoch();
    const uint64_t epoch = world.get_epoch();
    TerrainParams params;   // default: seeded, reads no file
    BiomeConfig biomes;     // defaults, no JSON load
    VegetationConfig veg;   // defaults, no JSON load

    // (1,6,1) is inside the 3x3x3 region test_pipeline_headless generates with
    // geometry in every chunk.
    CHECK(world.generate_chunk(1, 6, 1, epoch, params, biomes, veg));

    // The worker generates off-thread; the drain installs on this thread.
    // Poll until the chunk is resident or the attempts run out.
    bool installed = false;
    for (int i = 0; i < 4000 && !installed; ++i) {
        world.process_completed_chunks(epoch, 2.0, 8, 8, 8, 1, 6, 1, 8);
        installed = world.has_loaded_chunk(1, 6, 1);
        if (!installed) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    INFO("completed=", world.get_scheduler().completed_chunk_count(),
         " generating=", world.get_scheduler().generating_count(),
         " pending_light=", world.pending_lighting_count(),
         " pending_dirty=", world.pending_dirty_stage_count());
    CHECK(installed);

    ChunkData* data = world.get_chunk_data(1, 6, 1);
    REQUIRE(data != nullptr);
    CHECK_FALSE(data->is_all_air());
}
