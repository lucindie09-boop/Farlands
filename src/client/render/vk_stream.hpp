#ifndef FARLANDS_VK_STREAM_HPP
#define FARLANDS_VK_STREAM_HPP

// -----------------------------------------------------------------------------
// A streamed world for V1, built from the game's own pieces.
//
// The fixed-region driver (scene_chunks.cpp) generates, lights and meshes one
// neighbourhood once, before the loop, because that was enough to prove the core
// could draw with no engine in the link. This is the next question: can the same
// code STREAM -- keep a ring of chunks around a moving camera, generate what
// enters it on the worker pool, mesh it there and upload it as it arrives.
//
// Nothing here re-implements the game's policy. `ChunkWorld` generates and
// installs, `LightPropagator` runs both light passes, `MeshManager` owns the dirty
// queue, the workers and the upload, and `WorldUpdater::update` is the ring walk,
// the per-frame budgets and the unload pass. V1 supplies three things and no more:
// a render device, a thread pool and a material id.
// -----------------------------------------------------------------------------

#include "core/inventory.hpp"
#include "engine/collision_resolver.hpp"
#include "src/client/render/vk_scene.hpp"

namespace VoxelEngine {
class BlockEditor;
class Inventory;
class MeshManager;
class ThreadPool;
class WorldUpdater;
}

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vk1 {

class VulkanRenderDevice;

namespace detail {

// The game's own streaming LOD tiers, applied to the updater that pushes them to the
// mesh manager. Values and reasoning: vk_stream_lod.cpp.
void apply_game_lod(VoxelEngine::MeshManager& mesh, VoxelEngine::WorldUpdater& updater,
                    int32_t render_distance);
// The fourth LOD tier (mesh/far2_lod.hpp): a V1 tuning knob, not one of the
// game's own. `distance` at or below the far tier's disables it.
void apply_far2_lod(VoxelEngine::MeshManager& mesh, int32_t distance, float detail);

// The eye's two per-frame destinations: the updater's idea of the player, and the cull
// boxes the world's vertex shaders move out from under it (see vk_stream_cull.cpp).
void place_eye(VoxelEngine::WorldUpdater& updater, VoxelEngine::MeshManager& mesh,
               const Camera& camera);

// What the streaming half built, for the summary lines. Counts are read at the
// moment the question is asked, not accumulated, because a streamed world shrinks
// as well as grows when the camera leaves a ring.
struct StreamTotals {
    int32_t resident_chunks = 0;
    int32_t surfaces = 0;
    // Milliseconds from the first tick until the updater first reported the fill
    // settled (its sweep spent and its queues empty), and the resident count then.
    // Zero and unsettled when the run ended before that happened.
    double fill_ms = 0.0;
    int32_t fill_chunks = 0;
    bool settled = false;
    double elapsed_ms = 0.0;
};

// Owns the world, the mesh manager, the light pass and the updater for one V1 run.
// Construction is cheap; `start` wires them and bootstraps the registry.
class StreamedWorld {
public:
    StreamedWorld();
    ~StreamedWorld();
    StreamedWorld(const StreamedWorld&) = delete;
    StreamedWorld& operator=(const StreamedWorld&) = delete;

    // Installs the device through `render::install_device` (the mesh manager's
    // fallback and the place its material ids come from), registers V1's single
    // material, and wires the five objects together the way the engine's
    // controller does. False with a reason when the device will not take a material.
    // `region_size_xz` / `lod0_min_distance` are the far-merge tuning knobs
    // (0 keeps each default); they must land before streaming starts.
    // `far2_lod_distance` / `far2_lod_detail_level` are the fourth LOD tier's
    // start and detail (a distance at or below the far tier's disables it).
    bool start(VulkanRenderDevice& device, int32_t render_distance, std::string& why,
               int32_t region_size_xz = 0, int32_t lod0_min_distance = 0,
               int32_t far2_lod_distance = 50, float far2_lod_detail_level = 0.125f);

    // One frame: move the world's idea of the player to the camera, then run the
    // game's own update -- generation, installs, light, mesh queue, uploads. The
    // uploads reach the device here, on the frame thread, which is the known cost
    // of this shape (see the report in vk_scene.cpp).
    void tick(const Camera& camera, double delta);

    // True while the world still has work pending: the fill is not settled, a mesh is queued
    // or in flight, or an upload has not been drained. A capture under `--clock` waits this
    // out, because a frame drawn mid-fill is not a function of the pose and no cull A/B can
    // use two of them.
    [[nodiscard]] bool busy();

    [[nodiscard]] StreamTotals totals();
    // The world's collision resolver, for the player body: the game's own resolver
    // over the same `ChunkMap` the streamer fills, so a body collides with exactly
    // the world this run is drawing and nothing else.
    [[nodiscard]] VoxelEngine::CollisionResolver& collision_resolver();
    // The map itself, for the one question a resolver cannot answer: where the ground
    // is, so a body can be spawned on it rather than inside it.
    [[nodiscard]] VoxelEngine::ChunkMap& chunk_map();
    // The game's own editor over this run's world: the selection ray and the write path
    // (locking, light propagation, the dirty chunk) exactly as the game uses them, so an
    // edit in V1 is not a second write path that has to agree with the first one.
    [[nodiscard]] VoxelEngine::BlockEditor& block_editor();
    // The pool's live thread count. Printed by the run's own `[v1] stream:` line, because
    // a message that disagrees with the pool it describes is worse than no message: the
    // shared code's budgets come from this number.
    [[nodiscard]] int32_t worker_count() const;
    // The worker pool itself, for the mob route planner (`Mobs::set_thread_pool`): the same
    // pool generation and meshing share, so a path job queues behind them at normal priority
    // rather than starting a second one. Null before `start`.
    [[nodiscard]] VoxelEngine::ThreadPool* thread_pool();
    // The effective far-merge tuning, for the run's config line: an A/B on
    // other hardware has to say which region size and lod0 distance it ran.
    [[nodiscard]] int32_t far_region_size_xz() const;
    [[nodiscard]] int32_t lod0_region_min_distance() const;
    // The F3 screen's SPECS and GENERAL rows: the world's seed and the biome under a
    // column, both the same numbers the world itself generated from.
    [[nodiscard]] int64_t world_seed() const;
    [[nodiscard]] const char* biome_name_at(int32_t x, int32_t z) const;
    // The performance timer's own report, printed under `label`. Cumulative and never
    // reset, so it is called twice: once when the fill settles (the fill's own averages)
    // and once at the end of the run (that plus every measured frame).
    void print_timings(const char* label);
    // The same timer as a per-window delta: snapshots the cumulative totals and
    // prints what each phase spent since the last call, so the 1s stats line can
    // say where a streaming frame's CPU went without a second run.
    void print_perf_window();
    // The region-cull diagnostic: per-tier member/vertex counts split by whether
    // each member's own chunk box passes the frame's frustum -- how much merged
    // geometry the region AABBs draw that per-chunk culling would reject.
    void print_region_cull(const float view_projection[16]);
    // The one line a run leaves about the fill, in the existing style.
    void print_summary();
    // The highest water surface in the loaded ring, printed so a shot can be aimed at
    // it (`--find-water`). A scripted run cannot be steered to a lake by hand, and a
    // port of the water is worth nothing if the picture never has any in it.
    void print_water();
    // One block's id and name at a world cell, printed on demand (`--block x,y,z`): the way a
    // script checks that a save written by one run is the world the next run generates, and
    // the shape a headless parity line will take.
    void print_block(int32_t x, int32_t y, int32_t z);

    // The game's own save, through the same `ChunkWorld` calls the controller makes
    // (src/world/chunk_world_persistence.cpp): `start` loads the world metadata -- seed and
    // terrain parameters -- before anything generates, and writes one when the world has none,
    // which is `chunk_manager.cpp`'s own rule. These two carry the inventory, and `save_state`
    // is the quit path: flush the dirty chunks, then the metadata and the inventory.
    [[nodiscard]] bool load_inventory(VoxelEngine::Inventory& inventory);
    void save_state(const VoxelEngine::Inventory& inventory);
    // True when a save was found at start, so a run can say which world it opened.
    [[nodiscard]] bool opened_save() const;

    // The settings the menu drives, applied to the live world. A render distance moves the
    // updater's streaming ring, the mesh manager's draw ring and the far field's inner edge
    // together, so the next ticks stream the new ring and the old one unloads behind them.
    [[nodiscard]] bool set_render_distance(int32_t chunks);
    [[nodiscard]] int32_t render_distance() const;
    // `/squish`: the world bend's amount, told to the mesh manager as well as to the shader,
    // so the cull boxes grow with the curve the shader actually draws.
    void set_world_bend(float amount);

    // The Advanced Rendering page's world rows, each the game's own knob on the object that
    // honours it: the smooth-lighting switch on the mesh builder and the four LOD tiers on the
    // updater and the mesh manager together.
    void set_smooth_lighting(bool on);
    void set_lod_distance(int32_t chunks);
    void set_lod_detail_level(float level);
    void set_far_lod_distance(int32_t chunks);
    void set_far_lod_detail_level(float level);
    void set_far2_lod_distance(int32_t chunks);
    void set_far2_lod_detail_level(float level);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_STREAM_HPP
