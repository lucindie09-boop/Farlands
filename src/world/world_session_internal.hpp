#ifndef FARLANDS_WORLD_SESSION_INTERNAL_HPP
#define FARLANDS_WORLD_SESSION_INTERNAL_HPP

// -----------------------------------------------------------------------------
// `WorldSession`'s implementation struct, shared between the session's own files.
//
// The declaration order is the destruction order and is the game's own: the pool
// goes first so it is destroyed last, and the updater goes first among its users.
// -----------------------------------------------------------------------------

#include "world/world_session.hpp"

#include "core/performance_timer.hpp"
#include "core/thread_pool.hpp"
#include "core/worker_count.hpp"
#include "engine/collision_resolver.hpp"
#include "fluids/fluid_state_table.hpp"
#include "lighting/light_propagator.hpp"
#include "mesh/mesh_manager.hpp"
#include "world/block_editor.hpp"
#include "world/chunk_world.hpp"
#include "world/world_updater.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <memory>

namespace VoxelEngine {

class MeshManager;
class WorldUpdater;

// The two LOD setups `WorldSession::start` runs before the first tick; defined in
// world_session_lod.cpp beside the setters that move the same knobs later.
void apply_game_lod(MeshManager& mesh, WorldUpdater& updater, int32_t render_distance);
void apply_far2_lod(MeshManager& mesh, int32_t distance, float detail);

struct WorldSession::Impl {
    // Declared in reverse destruction order, which is the order the game uses: the
    // pool goes FIRST here so it is destroyed LAST, after the world and the mesh
    // manager that hold pointers into it and may still be finishing work when they
    // go. A pool torn down before its users is a join on threads touching freed
    // memory.
    //
    // Sized like the game's own pool and not smaller: see `default_worker_count()`.
    // A smaller pool runs a different budget policy under the same code.
    ThreadPool pool{default_worker_count()};
    PerformanceTimer perf_timer;
    // Then in destruction order: the updater goes first because it calls into all
    // three, the propagator and the mesh manager go before the world whose map they
    // read.
    ChunkWorld world;
    // The player body's collision resolver, declared right after the world because it
    // holds a pointer into that world's map.
    CollisionResolver resolver{&world.get_chunk_map()};
    MeshManager mesh;
    LightPropagator light;
    // The game's editor over all three: the selection ray, and the write path that takes
    // the 3x3x3 exclusive band, moves the light and marks the subchunk dirty. Declared
    // after them because it holds their addresses.
    BlockEditor editor{&world, &mesh, &light};
    // The bridge between a fluid state and the block that stores it, built from the
    // block table once it is read and handed to the updater: it is the only thing that
    // turns the simulation on (an empty table leaves every fluid entry point a no-op).
    // Declared BEFORE the updater, which holds its address, so it outlives it.
    fluids::FluidStateTable fluid_state_table;
    WorldUpdater updater;
    // The game's own worldgen documents, kept here as well as handed to the updater.
    // Without biomes.json there is no ocean, so the world has no surface water at all.
    WorldGenConfig worldgen;

    render::RenderDevice* device = nullptr;
    int32_t render_distance = 4;
    // The far2 tier pair last applied through the setters: the free config in
    // mesh/far2_lod.hpp holds no getter pair, so the session remembers what it set
    // for the setters' early-out.
    int32_t far2_distance = 0;
    float far2_detail = 0.125f;
    render::MaterialId material = render::kInvalidMaterial;

    uint64_t chunks_processed_total = 0;
    std::chrono::steady_clock::time_point started_at{};
    double elapsed_ms = 0.0;
    double fill_ms = 0.0;
    int32_t fill_chunks = 0;
    bool settled = false;
    // True when a save was on disk at start, so a run's line can say which world it is.
    bool had_save = false;
    // `print_perf_window`'s last snapshot of the timer's cumulative totals, so each
    // call reports the window's delta rather than the run's sum.
    std::array<double, static_cast<size_t>(TimerID::Count)> perf_window_prev{};
    // The same snapshot for the mesh worker's own timer (MeshBuilder's static
    // PerformanceTimer, which the session's `perf_timer` never sees): the four
    // task-phase timers a build's hold splits into.
    std::array<double, 4> worker_window_prev{};
};

} // namespace VoxelEngine

#endif // FARLANDS_WORLD_SESSION_INTERNAL_HPP
