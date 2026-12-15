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
#include "tools/vk/vk_scene.hpp"

namespace VoxelEngine {
class BlockEditor;
class Inventory;
class MeshManager;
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
    // controller does.
    //
    // `far_field` adds the game's own far field beyond the loaded world
    // (`src/lod/lod_grid.hpp`): its second pipeline, the presenter that carries its
    // clip disc and the camera's far plane, and the grid itself. It needs the camera,
    // because the far plane the mode raises is the camera's, and `shader_dir` because
    // its pipeline loads its own SPIR-V. False with a reason when the device will not
    // take a material or the far field's pipeline will not build.
    bool start(VulkanRenderDevice& device, int32_t render_distance, bool far_field,
               Camera& camera, const char* shader_dir, std::string& why);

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
    // The F3 screen's SPECS and GENERAL rows: the world's seed and the biome under a
    // column, both the same numbers the world itself generated from.
    [[nodiscard]] int64_t world_seed() const;
    [[nodiscard]] const char* biome_name_at(int32_t x, int32_t z) const;
    // The performance timer's own report, printed under `label`. Cumulative and never
    // reset, so it is called twice: once when the fill settles (the fill's own averages)
    // and once at the end of the run (that plus every measured frame).
    void print_timings(const char* label);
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
    // The far field is built on first use -- `--far` and the toggle run the same body -- and
    // turning it off keeps its pipeline and presenter, which the grid and the device point at.
    [[nodiscard]] bool set_render_distance(int32_t chunks);
    [[nodiscard]] int32_t render_distance() const;
    [[nodiscard]] bool set_far_field(bool on);
    [[nodiscard]] bool far_field_on() const;
    // `/squish`: the world bend's amount, told to the mesh manager as well as to the shader,
    // so the cull boxes grow with the curve the shader actually draws.
    void set_world_bend(float amount);

    // The Advanced Rendering page's world rows, each the game's own knob on the object that
    // honours it: the smooth-lighting switch on the mesh builder, the four LOD tiers on the
    // updater and the mesh manager together, and the far field's spacing and reach on its grid.
    // A far-field number stored before the mode is built is kept and applied when it is.
    void set_smooth_lighting(bool on);
    void set_lod_distance(int32_t chunks);
    void set_lod_detail_level(float level);
    void set_far_lod_distance(int32_t chunks);
    void set_far_lod_detail_level(float level);
    void set_far_grid_spacing(int32_t blocks);
    void set_far_grid_outer_rings(int32_t rings);

private:
    // Builds the far field on the first call and enables it; false with a reason when its
    // pipeline will not build, which is the same failure `start` reports.
    [[nodiscard]] bool enable_far_field(std::string& why);

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_STREAM_HPP
