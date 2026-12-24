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

#include "src/client/render/vk_stream.hpp"

#include "src/client/render/vk_stream_workers.hpp"
#include "src/client/render/vk_worldgen.hpp"

#include "core/performance_timer.hpp"
#include "core/thread_pool.hpp"
#include "fluids/fluid_state_table.hpp"
#include "lighting/light_propagator.hpp"
#include "mesh/mesh_manager.hpp"
#include "render/render_device.hpp"
#include "world/block_editor.hpp"
#include "world/chunk_world.hpp"
#include "world/world_updater.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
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
    // The game's own worldgen documents, kept here as well as handed to the updater.
    // Without biomes.json there is no ocean, so the world has no surface water at all.
    detail::WorldGenConfig worldgen;

    VulkanRenderDevice* device = nullptr;
    int32_t render_distance = 4;
    // The far2 tier pair last applied through apply_far2_lod / the setters:
    // the free config in mesh/far2_lod.hpp holds no getter pair, so the world
    // remembers what it set for the setters' early-out.
    int32_t far2_distance = 0;
    float far2_detail = 0.125f;
    VoxelEngine::render::MaterialId material = VoxelEngine::render::kInvalidMaterial;

    uint64_t chunks_processed_total = 0;
    std::chrono::steady_clock::time_point started_at{};
    double elapsed_ms = 0.0;
    double fill_ms = 0.0;
    int32_t fill_chunks = 0;
    bool settled = false;
    // True when a save was on disk at start, so the run's line can say which world it is.
    bool had_save = false;
    // `print_perf_window`'s last snapshot of the timer's cumulative totals, so each
    // call reports the window's delta rather than the run's sum.
    std::array<double, static_cast<size_t>(VoxelEngine::TimerID::Count)> perf_window_prev{};
};

// Runs the world's per-frame update and, when the update alone is slow, names
// the phases that spent it. `tick` stays a one-liner; the probe lives here so
// vk_stream.cpp stays under the 500-line cap. Takes the members rather than
// Impl: the struct is private to StreamedWorld.
inline void tick_world_update(VoxelEngine::WorldUpdater& updater,
                              VoxelEngine::ChunkWorld& world,
                              VoxelEngine::PerformanceTimer& perf_timer,
                              uint64_t& chunks_processed_total, double delta) {
    constexpr size_t kT = static_cast<size_t>(VoxelEngine::TimerID::Count);
    std::array<double, kT> before{};
    for (size_t i = 0; i < kT; ++i) {
        before[i] = perf_timer.get_total_ms(static_cast<VoxelEngine::TimerID>(i));
    }
    const auto t0 = std::chrono::steady_clock::now();
    // The whole per-frame pipeline, in the game's own order: generation sweep,
    // completion drains (install, light, dirty), mesh queue, upload, unload.
    updater.update(false, world.get_epoch(), chunks_processed_total, delta);
    const double update_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - t0).count();
    if (update_ms <= 12.0) return;
    struct Row { double ms; const char* name; };
    std::array<Row, kT> rows{};
    size_t n = 0;
    for (size_t i = 0; i < kT; ++i) {
        const VoxelEngine::TimerID id = static_cast<VoxelEngine::TimerID>(i);
        const double d = perf_timer.get_total_ms(id) - before[i];
        if (d >= 0.05) rows[n++] = {d, perf_timer.get_name(id)};
    }
    std::sort(rows.begin(), rows.begin() + static_cast<std::ptrdiff_t>(n),
              [](const Row& a, const Row& b) { return a.ms > b.ms; });
    std::printf("[slow-world] %.2f ms:", update_ms);
    for (size_t i = 0; i < n && i < 8; ++i) {
        std::printf(" %s %.2f", rows[i].name, rows[i].ms);
    }
    std::printf("\n");
    std::fflush(stdout);
}
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_STREAM_INTERNAL_HPP
