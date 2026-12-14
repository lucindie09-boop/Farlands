#ifndef FARLANDS_VK_STREAM_INTERNAL_HPP
#define FARLANDS_VK_STREAM_INTERNAL_HPP

// -----------------------------------------------------------------------------
// `StreamedWorld`'s implementation struct, shared between the streamer's own files.
//
// It moved here verbatim from `vk_stream.cpp` when that file reached the 500-line cap
// and the per-frame eye/cull call had to go in a second file (`vk_stream_cull.cpp`).
// A member function defined outside `vk_stream.cpp` cannot see the members otherwise.
//
// The declaration order is the destruction order and is the game's own: the pool
// goes first so it is destroyed last, and the updater goes first among its users.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_stream.hpp"

#include "tools/vk/vk_lod_pipeline.hpp"
#include "tools/vk/vk_lod_presenter.hpp"
#include "tools/vk/vk_stream_workers.hpp"
#include "tools/vk/vk_worldgen.hpp"

#include "core/performance_timer.hpp"
#include "core/thread_pool.hpp"
#include "fluids/fluid_state_table.hpp"
#include "lighting/light_propagator.hpp"
#include "lod/lod_grid.hpp"
#include "mesh/mesh_manager.hpp"
#include "render/render_device.hpp"
#include "world/block_editor.hpp"
#include "world/chunk_world.hpp"
#include "world/world_updater.hpp"

#include <chrono>
#include <cstdint>
#include <memory>

namespace vk1 {
namespace detail {

struct StreamedWorld::Impl {
    // Declared in reverse destruction order, which is the order the game uses: the
    // pool goes FIRST here so it is destroyed LAST, after the world and the mesh
    // manager that hold pointers into it and may still be finishing work when they
    // go. A pool torn down before its users is a join on threads touching freed
    // memory.
    //
    // Sized like the game's own pool and not smaller: see `default_worker_count()`
    // above. A four-thread V1 was a different budget policy under the same code, which
    // is a measurement of the policy rather than of the driver.
    VoxelEngine::ThreadPool pool{default_worker_count()};
    VoxelEngine::PerformanceTimer perf_timer;
    // Then in destruction order: the updater goes first because it calls into all
    // three, the propagator and the mesh manager go before the world whose map they
    // read.
    VoxelEngine::ChunkWorld world;
    // The body's collision resolver, declared right after the world because it holds
    // a pointer into that world's map. The player body is the only user.
    VoxelEngine::CollisionResolver resolver{&world.get_chunk_map()};
    VoxelEngine::MeshManager mesh;
    VoxelEngine::LightPropagator light;
    // The game's editor over all three: the selection ray, and the write path that takes
    // the 3x3x3 exclusive band, moves the light and marks the subchunk dirty. Declared
    // after them because it holds their addresses.
    VoxelEngine::BlockEditor editor{&world, &mesh, &light};
    // The bridge between a fluid state and the block that stores it, built from the
    // block table once it is read and handed to the updater: it is the only thing that
    // turns the simulation on (an empty table leaves every fluid entry point a no-op).
    // Declared BEFORE the updater, which holds its address, so it outlives it.
    VoxelEngine::fluids::FluidStateTable fluid_state_table;
    VoxelEngine::WorldUpdater updater;
    // The game's own worldgen documents, kept here as well as handed to the updater: the far
    // field asks for the biome table and the updater does not hand its copy back out
    // (`VoxelEngineController::lod_grid_biomes` is the same arrangement). Without
    // biomes.json there is no ocean, so the world has no surface water at all.
    detail::WorldGenConfig worldgen;
    // The far field, when the run asks for it. Declared after the world so it dies
    // before it, and after the pool for the same reason everything else is: its tile
    // builds run on that pool, and a grid destroyed under its own workers would be the
    // teardown fault `~StreamedWorld` exists to prevent. The presenter is declared
    // before the grid because the grid holds a pointer to it, and the pipeline before
    // the presenter because the presenter draws with it (the device keeps a pointer to
    // the pipeline as well, and dies after all three).
    LodPipeline lod_pipeline;
    std::unique_ptr<LodPresenter> lod_presenter;
    VoxelEngine::LodGrid far_grid;
    bool far_on = false;
    // The far field's two Advanced Rendering rows as the menu set them, kept here so a value
    // moved before the mode is built is applied on the build (`enable_far_field`).
    int32_t far_spacing = 32;
    // -1 leaves the grid's own ladder reach alone.
    int32_t far_outer_rings = -1;

    VulkanRenderDevice* device = nullptr;
    // Where the far field's pipeline is built from when the menu turns it on: the camera and
    // shader directory the start call was given, so a toggle and `--far` build the mode
    // through one body of code.
    Camera* camera = nullptr;
    const char* shader_dir = nullptr;
    bool lod_built = false;
    int32_t render_distance = 4;
    VoxelEngine::render::MaterialId material = VoxelEngine::render::kInvalidMaterial;

    uint64_t chunks_processed_total = 0;
    std::chrono::steady_clock::time_point started_at{};
    double elapsed_ms = 0.0;
    double fill_ms = 0.0;
    int32_t fill_chunks = 0;
    bool settled = false;
    // True when a save was on disk at start, so the run's line can say which world it is.
    bool had_save = false;
};
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_STREAM_INTERNAL_HPP
