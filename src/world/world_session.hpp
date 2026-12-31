#ifndef FARLANDS_WORLD_SESSION_HPP
#define FARLANDS_WORLD_SESSION_HPP

// -----------------------------------------------------------------------------
// The single game-session object between the simulation and whatever draws it.
//
// A `WorldSession` owns the whole simulated world: the chunk world, the streaming
// updater, the mesh manager, the light propagator, the block editor, the fluid table,
// the worker pool and the performance timer -- wired in the order the controller wires
// them. What it does NOT own is a renderer: it talks to the world
// through `render::RenderDevice`, the engine-free seam in src/render, so the same
// object runs under Vulkan today and under a headless recording device in a test.
//
// The API is deliberately the shape a network session needs later: `start` builds the
// world once, `tick(eye, delta)` advances it one frame, and the accessors hand out the
// pieces a client or a server reads state from (the chunk map, the collision resolver,
// the editor, the pool). Entity simulation (mobs, drops, the player body) layers on
// top of these same objects rather than beside them.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "render/render_device.hpp"
#include "world/worldgen_files.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

namespace VoxelEngine {

class BlockEditor;
class ChunkMap;
class ChunkWorld;
class CollisionResolver;
class Inventory;
class MeshManager;
class PerformanceTimer;
class ThreadPool;
class WorldUpdater;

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

// What is still draining behind `settled`, for /genstats. Expensive to compute
// (it walks the chunk map and the far-region table), so it is a separate call
// the chat command makes on demand -- totals() runs every frame and must stay
// O(1). `pending_mesh_reasons` is the MeshManager::PendingMeshReason bitmask.
struct StreamBacklog {
    int32_t pending_installs = 0;
    int32_t pending_lighting = 0;
    int32_t pending_dirty_mesh = 0;
    int32_t mesh_queue = 0;
    int32_t immediate_mesh_queue = 0;
    int32_t pending_mesh_reasons = 0;
    int32_t far_regions = 0;
    int32_t completed_far_regions = 0;
    int32_t active_far_regions = 0;
    int32_t far_region_sources = 0;
    int32_t visible_chunk_instances = 0;
};

class WorldSession {
public:
    WorldSession();
    ~WorldSession();
    WorldSession(const WorldSession&) = delete;
    WorldSession& operator=(const WorldSession&) = delete;

    // Wires the world, the mesh manager, the light pass and the updater together the
    // way the controller did, against `device` (which must already be the
    // installed render device or become one here). `water_material` is the device's
    // liquid surface id; `kInvalidMaterial` makes water draw as solid. False with a
    // reason when the device will not take a material.
    //
    // The block registry must already be loaded: generation cannot run without it,
    // and loading it is the host's business (a client reads data/, a test builds a
    // table in code). The fluid state table is built here, from that registry.
    //
    // `region_size_xz` / `lod0_min_distance` are the far-merge tuning knobs
    // (0 keeps each default); they must land before streaming starts.
    // `far2_dist` / `far2_lvl` are the fourth LOD tier's
    // start and detail (a distance at or below the far tier's disables it).
    bool start(render::RenderDevice& device, render::MaterialId water_material,
               int32_t render_distance, std::string& why,
               int32_t region_size_xz = 0, int32_t lod0_min_distance = 0,
               int32_t far2_dist = 50, float far2_lvl = 0.125f);

    // One frame: move the world's idea of the player to the eye, then run the
    // world update -- generation, installs, light, mesh queue, uploads. The
    // uploads reach the device here, on the caller's thread.
    void tick(const farlands::Vec3& eye, double delta);

    // True while the world still has work pending: the fill is not settled, a mesh is
    // queued or in flight, or an upload has not been drained.
    [[nodiscard]] bool busy();

    [[nodiscard]] StreamTotals totals();
    // On-demand only: walks the chunk map and far-region table. Never call it
    // per frame -- see StreamBacklog.
    [[nodiscard]] StreamBacklog backlog();

    // -- the pieces a driver reads state from ---------------------------------
    [[nodiscard]] BlockEditor& block_editor();
    [[nodiscard]] ChunkMap& chunk_map();
    [[nodiscard]] ChunkWorld& chunk_world();
    [[nodiscard]] CollisionResolver& collision_resolver();
    [[nodiscard]] ThreadPool* thread_pool();
    [[nodiscard]] WorldUpdater& world_updater();
    [[nodiscard]] PerformanceTimer& perf_timer();
    [[nodiscard]] int32_t worker_count() const;
    // The effective far-merge tuning, for a config line: an A/B on other hardware
    // has to say which region size and lod0 distance it ran.
    [[nodiscard]] int32_t far_region_size_xz() const;
    [[nodiscard]] int32_t lod0_region_min_distance() const;
    // The F3 screen's SPECS and GENERAL rows: the world's seed and the biome under a
    // column, both the same numbers the world itself generated from.
    [[nodiscard]] int64_t world_seed() const;
    [[nodiscard]] const char* biome_name_at(int32_t x, int32_t z) const;
    // The render device the session was started against, for stats the device
    // interface does not carry (a drawn-surface count, for one).
    [[nodiscard]] render::RenderDevice* render_device() const;

    // -- the save file ----------------------------------------------------------
    // `start` loads the world metadata -- seed and terrain parameters -- before
    // anything generates, and writes one when the world has none. `load_inventory`
    // and `save_state` carry the inventory; `save_state` is the quit path: flush the
    // dirty chunks, then the metadata and the inventory. `dir_label` is only printed.
    [[nodiscard]] bool load_inventory(Inventory& inventory);
    void save_state(const Inventory& inventory, const char* dir_label);
    // True when a save was found at start, so a run can say which world it opened.
    [[nodiscard]] bool opened_save() const;

    // -- settings the menu drives ----------------------------------------------
    // A render distance moves the updater's streaming ring, the mesh manager's draw
    // ring and the far field's inner edge together.
    [[nodiscard]] bool set_render_distance(int32_t chunks);
    [[nodiscard]] int32_t render_distance() const;
    // The world bend's amount, told to the mesh manager as well as to the shader,
    // so the cull boxes grow with the curve the shader actually draws.
    void set_world_bend(float amount);

    // The Advanced Rendering page's world rows, each a knob on the object
    // that honours it: the smooth-lighting switch on the mesh builder and the four
    // LOD tiers on the updater and the mesh manager together.
    void set_smooth_lighting(bool on);
    void set_lod_distance(int32_t chunks);
    void set_lod_detail_level(float level);
    void set_far_lod_distance(int32_t chunks);
    void set_far_lod_detail_level(float level);
    void set_far2_lod_distance(int32_t chunks);
    void set_far2_lod_detail_level(float level);

    // -- reporting ---------------------------------------------------------------
    // The performance timer's own report, printed under `label`. Cumulative and never
    // reset, so it is called twice: once when the fill settles and once at the end.
    void print_timings(const char* label);
    // The same timer as a per-window delta: snapshots the cumulative totals and prints
    // what each phase spent since the last call.
    void print_perf_window();
    // The region-cull diagnostic: per-tier member/vertex counts split by whether each
    // member's own chunk box passes the frame's frustum.
    void print_region_cull(const float view_projection[16]);
    // One block's id and name at a world cell, printed on demand.
    void print_block(int32_t x, int32_t y, int32_t z);
    // The highest water surface in the loaded ring, printed so a shot can be aimed at
    // it. A scripted run cannot be steered to a lake by hand.
    void print_water();
    // The one line a run leaves about the fill, in the existing style.
    void print_summary();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace VoxelEngine

#endif // FARLANDS_WORLD_SESSION_HPP
