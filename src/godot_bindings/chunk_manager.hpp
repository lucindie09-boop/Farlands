#ifndef FARLANDS_CHUNK_MANAGER_HPP
#define FARLANDS_CHUNK_MANAGER_HPP
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/variant/vector3.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/aabb.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <memory>

#include "core/performance_timer.hpp"
#include "godot_bindings/render_stats_source_godot.hpp"
#include "core/block_types.hpp"
#include "core/shape_resolver.hpp"

namespace godot {
class Node;
class Node3D;
class WorldEnvironment;
class DirectionalLight3D;
class Image;
class ShaderMaterial;
}

// The off-frame biome search (godot_bindings/biome_search.hpp): one of the HUD's
// own classes, not an engine one.
class BiomeSearch;

// A non-player body on the player's own movement sim (godot_bindings/mob_body.hpp).
// Returned by value, so callers that use it include the definition; this header does not.
class MobBody;

namespace VoxelEngine {
class VoxelEngineController;
class CollisionResolver;
class Inventory;
class ItemPairSolver;
class ItemBodySolver;
namespace nav {
class PathService;
class NavFieldService;
}
}

namespace VoxelEngine {

// -------------------------------------------------------------------------
// ChunkManager — Godot-facing Node3D that delegates to VoxelEngineController.
// All engine logic lives in the controller; this class is a thin wrapper
// for Godot lifecycle, property binding, and player node resolution.
// -------------------------------------------------------------------------
class ChunkManager : public godot::Node3D {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(ChunkManager, godot::Node3D)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    ChunkManager();
    ~ChunkManager() override;

    void _ready() override;
    void _enter_tree() override;
    void _exit_tree() override;
    void _process(double delta) override;

    // Godot-bound API (thin wrappers)
    void set_seed(int32_t p_seed);
    int32_t get_seed() const;

    // When this shared library was COMPILED. Reported in game, because the one
    // question that has cost the most time here is "is the build I just made the one
    // that is running?" — Godot does not hot-reload a GDExtension, and an editor left
    // open holds the image it loaded at startup. `/version` prints this.
    godot::String engine_build_stamp() const;
    int32_t get_chunk_size() const;
    int32_t get_world_slices() const;

    void set_render_distance(int32_t distance);
    int32_t get_render_distance() const;

    void set_player_position(const godot::Vector3& position);
    godot::Vector3 get_player_position() const;

    void set_player_path(const godot::NodePath& path);
    godot::NodePath get_player_path() const;

    void set_auto_update(bool enabled);
    bool get_auto_update() const;

    void update_chunks();

    void generate_chunk(int32_t chunk_x, int32_t chunk_y, int32_t chunk_z);
    void unload_chunk(int32_t chunk_x, int32_t chunk_y, int32_t chunk_z);

    void set_sea_level(float level);
    float get_sea_level() const;


    void set_biome_size(float size);
    float get_biome_size() const;

    // The squish test toggle: a kept region of terrain one chunk slice tall by
    // default, for measuring the horizontal half of generation without the
    // vertical half. See worldgen/terrain_squish.hpp; only regenerating chunks
    // pick it up.
    void set_squish_enabled(bool enabled);
    bool get_squish_enabled() const;
    void set_squish_slice(int32_t slice);
    int32_t get_squish_slice() const;
    void set_squish_span(int32_t span);
    int32_t get_squish_span() const;

    godot::String get_performance_report();
    godot::Dictionary get_chunk_storage_histogram() const;
    godot::String get_light_profile_report();
    godot::String get_generation_path_report();
    godot::String get_install_profile_report();
    godot::String get_slow_frame_report(int32_t frames, double slow_frame_ms);

    void set_chunk_scenario(int32_t chunk_x, int32_t chunk_y, int32_t chunk_z);
    void clear_editor_chunks();


    void set_editor_enabled(bool enabled);
    bool get_editor_enabled() const;

    void set_editor_render_distance(int32_t distance);
    int32_t get_editor_render_distance() const;

    godot::Dictionary raycast_from_camera(double max_distance);
    // A block ray from an arbitrary origin and direction — a mob's line of sight. The camera
    // form above exists for the player's aim and has to start at the eye; this one asks nothing
    // of a camera, a player or an aiming node.
    godot::Dictionary raycast(godot::Vector3 origin, godot::Vector3 direction,
                              double max_distance);

    void set_block(int32_t world_x, int32_t world_y, int32_t world_z, int block_id);
    // Bounded generated-water wake radius: 0 disables the prototype, 2 is the
    // shipping default. Only probes call it.
    void set_water_wake_radius(int radius);
    int get_block(int32_t world_x, int32_t world_y, int32_t world_z);
    godot::String get_block_name(int block_id);
    godot::Array get_selection_boxes(int block_id);
    // What the mesh actually draws at this position: neighbour-dependent parts
    // (a fence's arms) are resolved, unlike get_selection_boxes, which is the
    // canonical flattening and needs no world.
    godot::Array get_selection_boxes_at(int block_id, int32_t world_x, int32_t world_y,
                                        int32_t world_z);
    // The light of a world block cell, brightness-mapped exactly like the light
    // baked into terrain vertices: (block r, g, b, sky), each 0..1. Items -- a
    // dropped block, the held one -- read this so they are lit by the cell they
    // occupy rather than by the engine's own lights.
    godot::Vector4 get_light_at(int32_t world_x, int32_t world_y, int32_t world_z);
    // Hands the world's current lighting to one item material, so a held or
    // dropped mesh runs the terrain's light model instead of the engine's.
    void apply_item_lighting(const godot::Ref<godot::ShaderMaterial>& material);
    void set_entity_lights(const godot::PackedVector3Array& positions,
                           const godot::PackedInt32Array& item_ids);
    // The world's sky-light tint used by the menu accent: white at every hour since the
    // sunrise/sunset ground tint was removed, kept for the UI (see
    // EnvironmentController::get_body_sky_warmth).
    godot::Color get_body_sky_warmth();

#ifdef DEBUG_ENABLED
    // Faults on purpose, to prove the crash-report handler works end to end (debug/crash_dump.hpp).
    // Debug builds only: a method that takes the process down must not be callable by accident.
    void debug_crash_for_test();

    // Packs a known transform through both the engine and our own instance-buffer packing and
    // answers whether they agree (render/multimesh_instance_layout.hpp); bound so a probe can ask.
    bool debug_multimesh_layout_ok();
#endif

    // Nearest column of the named biome (ocean/hills) within max_radius
    // blocks of (center_x, center_z). Returns {found: bool, x, y, z}.
    // Block files from other tools, from the bytes of a .schematic to blocks in
    // the world. GDScript reads the file (it is the side that knows about res://
    // and user://) and gets back the counters that say what landed and what the
    // table could not place. Options: fluids, substitutes, replace_solid,
    // write_air, max_cells.
    godot::Dictionary inspect_schematic(const godot::PackedByteArray& bytes,
                                        const godot::Dictionary& options);
    // The same plan anchored at a world position, plus the cells to draw it with:
    // four int32 per cell (x, y, z, block) in `cells`, sampled down to
    // options["preview_cells"]. Writes nothing — this is what the wand's ghost is
    // built from, and what a menu uses to say how big the paste would be.
    godot::Dictionary preview_schematic(const godot::PackedByteArray& bytes, int32_t origin_x,
                                        int32_t origin_y, int32_t origin_z,
                                        const godot::Dictionary& options);
    godot::Dictionary paste_schematic(const godot::PackedByteArray& bytes, int32_t origin_x,
                                      int32_t origin_y, int32_t origin_z,
                                      const godot::Dictionary& options);
    godot::Dictionary undo_paste();
    // Live state of a paste that is waiting for chunks to generate, and the
    // one-shot report of the last one that finished (empty when nothing is
    // waiting and nothing has finished since the last call).
    godot::Dictionary get_pending_paste();
    godot::Dictionary take_paste_completion();
    int64_t paste_undo_cells();

    godot::Dictionary find_biome(const godot::String& biome_name, int32_t center_x,
                                 int32_t center_z, int32_t max_radius);
    // The radius the search can actually cover inside its probe budget. The chat
    // asks for this instead of a number the walk would give up short of.
    int32_t get_biome_search_radius() const;
    // A search with a generator of its own, which may be run on a thread: the
    // chat uses it so /locatebiome never stalls the frame it was typed on.
    godot::Ref<BiomeSearch> make_biome_search();
    // A body moved by the player's own movement simulation: the same 20 Hz ticks, the
    // same collision, step-up and swimming, the same render interpolation, for an entity
    // that is not the player. It owns its position and velocity; the caller owns the
    // node it is drawn at.
    godot::Ref<MobBody> make_mob_body();
    // The biome at a column ("plains"), for the F3 debug screen.
    godot::String get_biome_at(int32_t world_x, int32_t world_z);
    // {total_us, count}: the controller's cumulative process_total and its sample
    // count -- the "our C++ per frame" line of the perf report. The F3 screen diffs
    // two reads, so the per-frame cost stays exact at any session length.
    godot::Dictionary get_process_clock();

    godot::Dictionary resolve_voxel_collision(const godot::Vector3& position, const godot::Vector3& motion, const godot::Vector3& size);
    // Every point of `points` inside solid geometry: the point, the face normal
    // that pushes it out, and how deep it is. These are what a solver turns a
    // body with -- torque comes from WHERE it touched, which a sweep cannot say.
    godot::Array contacts_for_points(const godot::PackedVector3Array& points, float radius);
    // How deep a TURNED body is inside the world, with the normal that pushes it out: `offsets`
    // and `halves` are the body's own boxes in its own space, so a stair is guarded as its two
    // boxes and not the block around them. An exact convex test -- it holds along an edge too.
    godot::Dictionary turned_boxes_contact(const godot::Vector3& centre,
                                           const godot::PackedVector3Array& offsets,
                                           const godot::PackedVector3Array& halves,
                                           const godot::Basis& basis);
    // The dropped items' bodies against EACH OTHER for one substep: the state dictionary is
    // gathered by the caller (see engine/item_pair_solver.hpp) and the solved arrays written back.
    void solve_item_pairs(godot::Dictionary bodies, float delta);
    // The same bodies' WHOLE substep -- gravity, damping, the turn, the move,
    // the world's contacts and guard, the impulses, the push-out, the pair
    // solve, and the rest decision -- in one call. The state dictionary adds the
    // rest timer (in and out) and the grounded output; see
    // engine/item_body_solver.hpp.
    void solve_item_bodies(godot::Dictionary bodies, float delta);

    // Pathfinding, described in docs/pathfinding.md. request_path queues a ground route on a
    // worker and returns its job id (0 when unavailable); poll_paths drains what finished. A hit
    // cap returns a truncated partial route: `max_expansions` is the real bound, `max_ms` (0 off)
    // a contended-machine ceiling.
    // `body_height` is the body the route is for: a goblin's 1.4375 fits under what a 1.8 cannot.
    int64_t request_path(const godot::Vector3& from, const godot::Vector3& to,
                         int32_t max_expansions = 20000, double max_ms = 32.0,
                         float body_height = 1.8f);

    godot::Array poll_paths();

    // The crowd's shared field (NavFieldService): support cells toward `goal`, empty while no field
    // is ready (ask request_path then). Built once a dozen callers ask inside a second; `count`
    // bounds the cells, not the reach.
    // `body_height` as request_path: another body's answer is empty, not a wrong-clearance walk.
    godot::PackedVector3Array flow_route(const godot::Vector3& goal, const godot::Vector3& from,
                                         int32_t count = 8, float body_height = 1.8f);
    godot::Dictionary get_flow_stats() const;
    // The planner's admission control: in flight, the cap, refused asks, delivered plans.
    godot::Dictionary get_path_stats() const;

    // The flow simulation's ticking: last tick's cells/writes/milliseconds, the
    // work still queued, and how many cells were left alone this tick because a
    // chunk their window needs is not loaded.
    godot::Dictionary get_fluid_stats();

    // The generation sweep's counters (see WorldUpdater::GenerationStats): how
    // many candidate offsets each pass examines, why the rejected ones were
    // rejected, and how many became real generations. Read by /genstats.
    godot::Dictionary get_generation_stats();
    void reset_generation_stats();

    // Jobs still running. Cheap enough to poll per frame.
    int32_t get_pending_paths() const;

    VoxelEngine::CollisionResolver* get_collision_resolver();

    void set_smooth_lighting(bool enabled);
    bool get_smooth_lighting() const;

    // World Bend and the Horizon Curve move vertices in a vertex shader, which runs after the
    // engine culled the chunk against where it used to be; the boxes are grown to match in
    // _process. Off by default, and doing nothing while both are off.
    void set_world_bend(bool enabled, double amount, double radius, double rise);
    void set_world_horizon(bool enabled, double radius);

    // Whether chunks are still being generated or meshed, so a caller can wait
    // for a settled world rather than guessing a number of frames.
    bool has_pending_mesh_work() const;
    bool is_fill_settled() const;
    // Cheap per-frame view of the generation/install tail: loaded chunks, the worker
    // and completed queues, the two main-thread stage queues (used by the fill probe).
    godot::Dictionary get_stream_snapshot() const;
    int32_t get_pending_chunk_mesh_count() const;
    int32_t get_visible_pending_chunk_mesh_count() const;
    godot::Dictionary get_visible_pending_lod_split() const;
    godot::Dictionary get_pending_far_geometry() const;
    godot::Dictionary get_visible_far_holes(const godot::Vector3& eye) const;
    godot::Dictionary get_visible_far_holes_screen(const godot::Transform3D& camera,
                                                   const godot::Projection& projection,
                                                   const godot::Vector2& viewport) const;
    int32_t get_pending_mesh_reasons() const;
    godot::Dictionary get_mesh_pop_outcomes() const;
    int32_t get_mesh_rebuild_budget() const;
    int64_t get_mesh_queue_stop_counts_view() const;
    int64_t get_mesh_queue_stop_counts_backlog() const;
    int64_t get_mesh_queue_builds() const;
    int64_t get_mesh_queue_rejects() const;
    godot::Dictionary get_region_spike_stats() const;
    // The headless parity run inside the extension: prints `bin/parity_sim`'s lines.
    godot::String sim_parity(int32_t ticks) const;

    // The seed-grid far mode (docs/lod-modes.md): terrain beyond the loaded world.
    void set_lod_grid_enabled(bool enabled);
    bool get_lod_grid_enabled() const;
    void set_lod_grid_spacing(int32_t blocks);
    int32_t get_lod_grid_spacing() const;
    void set_lod_grid_rings(int32_t rings);
    int32_t get_lod_grid_rings() const;
    void set_lod_grid_outer_rings(int32_t rings);
    int32_t get_lod_grid_outer_rings() const;
    godot::Dictionary get_lod_grid_stats() const;
    // The far field's own data, for a probe: the sampler's answer for one column and
    // the height every water vertex of the built tiles sits at (lod/lod_grid_debug.cpp).
    godot::Dictionary debug_lod_grid_column(int32_t x, int32_t z) const;
    godot::Dictionary debug_lod_grid_water() const;

    void set_lod_distance(int32_t distance);
    int32_t get_lod_distance() const;
    void set_lod_detail_level(float level);
    float get_lod_detail_level() const;
    void set_far_lod_distance(int32_t distance);
    int32_t get_far_lod_distance() const;
    void set_far_lod_detail_level(float level);
    float get_far_lod_detail_level() const;

    void set_player_light_enabled(bool enabled);
    bool get_player_light_enabled() const;

    void set_player_light_level(int32_t level);
    int32_t get_player_light_level() const;

    void set_player_light_color(const godot::Color& color);
    godot::Color get_player_light_color() const;

void set_day_time(double t);
double get_day_time() const;
void set_time(double t);
double get_time() const;
godot::Vector3 get_sun_direction() const;

    void set_day_night_cycle_enabled(bool enabled);
    bool get_day_night_cycle_enabled() const;
void toggle_day_night_cycle();

    void set_day_duration(double duration);
    double get_day_duration() const;
    double get_default_day_duration() const;
    double get_min_day_duration() const;

    void set_day_sky_intensity(double intensity);
    double get_day_sky_intensity() const;

    void set_night_sky_intensity(double intensity);
    double get_night_sky_intensity() const;

    void set_day_sky_color(const godot::Color& color);
    godot::Color get_day_sky_color() const;

    void set_night_sky_color(const godot::Color& color);
    godot::Color get_night_sky_color() const;

    void set_day_zenith_color(const godot::Color& color);
    godot::Color get_day_zenith_color() const;
    void set_night_zenith_color(const godot::Color& color);
    godot::Color get_night_zenith_color() const;

    void set_day_horizon_color(const godot::Color& color);
    godot::Color get_day_horizon_color() const;
    void set_night_horizon_color(const godot::Color& color);
    godot::Color get_night_horizon_color() const;

    void set_contrast(double contrast);
    double get_contrast() const;

    void set_saturation(double saturation);
    double get_saturation() const;

    void set_ao_color(const godot::Color& color);
    godot::Color get_ao_color() const;
    void set_ao_strength(double strength);
    double get_ao_strength() const;
    void set_darkness_color(const godot::Color& color);
    godot::Color get_darkness_color() const;

    void set_fog_density(double density);
    double get_fog_density() const;
    void set_fog_mode(int32_t mode);
    int32_t get_fog_mode() const;

    // --- Liquid Texture Lab live preview ----------------------------------
    // The lab generates an animated strip in C++ and then hands the world one
    // frame at a time; these three are the whole interface for that. The layer
    // is looked up by texture name ("water", "lava", "acid"), so a name the
    // active block set does not use reports found=false instead of writing over
    // the fallback layer.
    //
    // Shape/state of the layer that push_texture_frame would write into.
    godot::Dictionary get_texture_layer_info(const godot::String& texture_name);
    // The layer's current pixels (null when the array has no such layer).
    // Best effort only: Godot 4.7 answers null even for an array it just built.
    godot::Ref<godot::Image> get_texture_layer_image(const godot::String& texture_name);
    // The frame as it would actually be pushed: RGBA8, the array's resolution,
    // with mipmaps if the array has them. null when the name has no layer or the
    // array is compressed. This is the half of the live path that is worth
    // testing — update_layer() itself is Godot's.
    godot::Ref<godot::Image> fit_texture_frame(const godot::String& texture_name, const godot::Ref<godot::Image>& frame);
    // Overwrites that layer with `frame`. The frame is converted to RGBA8,
    // resized to the array's resolution and given mipmaps if the array has
    // them, so any lab resolution lands safely. false when the name has no
    // layer or the array is compressed (a compressed layer cannot take an
    // uncompressed frame).
    bool push_texture_frame(const godot::String& texture_name, const godot::Ref<godot::Image>& frame);
    // Puts the original image back: the active texture pack's override if there
    // is one, else the built-in PNG.
    bool restore_texture_layer(const godot::String& texture_name);

    void set_mipmaps_enabled(bool enabled);
    bool get_mipmaps_enabled() const;
    void set_mipmap_bias(double bias);
    double get_mipmap_bias() const;
    void set_textures_enabled(bool enabled);
    bool get_textures_enabled() const;
    void set_compression_enabled(bool enabled);
    bool get_compression_enabled() const;

    void set_vegetation_enabled(bool enabled);
    bool get_vegetation_enabled() const;

    void set_move_speed_multiplier(float multiplier);
    float get_move_speed_multiplier() const;

    void save_world_metadata();
    bool load_world_metadata();
    bool world_metadata_exists() const;
    void flush_dirty_chunks();

    // The worker pool size the current run actually created, for probes and
    // reports; 0 before initialize() or after shutdown().
    int32_t get_worker_count() const;
    godot::Dictionary get_pool_stats() const;

    VoxelEngineController* get_controller() { return controller.get(); }
    const VoxelEngineController* get_controller() const { return controller.get(); }

    static PerformanceTimer& get_perf_timer();

protected:
    static void _bind_methods();

private:
    void update_mouse_mode();
    void update_environment();

    std::unique_ptr<VoxelEngineController> controller;
    // Created on first use: it needs the controller's thread pool and chunk map.
    std::unique_ptr<VoxelEngine::nav::PathService> path_service;
    std::unique_ptr<VoxelEngine::nav::NavFieldService> field_service;  // the crowd's one field
    // Created on first use. Scratch and settings only: the items' state belongs
    // to the caller, which is the script that owns them.
    std::unique_ptr<VoxelEngine::ItemPairSolver> item_pair_solver;
    std::unique_ptr<VoxelEngine::ItemBodySolver> item_body_solver;
    godot::NodePath player_path = godot::NodePath("../Player");
    // The frame report's engine half (the viewport's timings and the monitors); it
    // holds this node, so the controller sees only the seam.
    GodotRenderStatsSource render_stats_source{this};
    // Cached scene nodes are ObjectIDs re-resolved through ObjectDB, never raw pointers: a
    // cached node can be freed while this manager lives, and a raw pointer would then be a
    // use-after-free. An ID of a freed object resolves to nullptr. 0 is invalid.
    uint64_t cached_player_id = 0;
    uint64_t cached_camera_id = 0;
    uint64_t cached_world_env_id = 0;
    uint64_t cached_sun_light_id = 0;
    uint64_t cached_env_parent_id = 0;
    bool ready_for_auto_update = false;
    float move_speed_multiplier_ = 1.0f;
};

} // namespace VoxelEngine

#endif // FARLANDS_CHUNK_MANAGER_HPP
