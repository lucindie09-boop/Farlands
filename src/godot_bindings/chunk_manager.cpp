#include "godot_bindings/chunk_manager.hpp"

#include "core/thread_pool.hpp"
#include "godot_bindings/convert.hpp"
#include "godot_bindings/biome_search.hpp"
#include "godot_bindings/render_services.hpp"
#include "godot_bindings/cached_node.hpp"
// Complete here, not forward-declared as in the header: binding a method that returns
// godot::Ref<MobBody> needs its metadata definition.
#include "godot_bindings/mob_body.hpp"
#include "engine/item_body_solver.hpp"
#include "engine/item_pair_solver.hpp"
#include "engine/voxel_engine_controller.hpp"
#include "godot_bindings/lod_grid_presenter.hpp"
#include "pathfinding/nav_field_service.hpp"
#include "pathfinding/path_service.hpp"
#include "render/multimesh_instance_layout.hpp"

#include <godot_cpp/core/object.hpp>
#include <godot_cpp/classes/editor_interface.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/variant/string.hpp>

using namespace godot;

// resolve_cached<T>() / cache_object<T>() come from godot_bindings/cached_node.hpp:
// every scene node this class caches is held as an instance ID and resolved on
// use, so a freed or replaced node degrades to "not found" and re-resolves from
// the scene instead of becoming a use-after-free.
using namespace VoxelEngine;

// See render_services.hpp: built on first use, updated on every _enter_tree.

ChunkManager::ChunkManager() {
    controller = std::make_unique<VoxelEngineController>();
    controller->initialize();
}

ChunkManager::~ChunkManager() {
    controller->shutdown();
    controller.reset();
}

PerformanceTimer& ChunkManager::get_perf_timer() {
    return VoxelEngineController::get_perf_timer();
}

void ChunkManager::_ready() {
#ifdef DEBUG_ENABLED
    // Once, at startup, because the thing it checks fails silently: a build preview
    // packed in the wrong float order draws mangled instances off screen and shows
    // only its outline, with nothing in the log to say why. Debug builds only, and it
    // says nothing at all when it agrees — or when there is no renderer to ask.
    {
        std::string layout_report;
        if (!render::verify_multimesh_instance_layout(layout_report)) {
            ERR_PRINT(String(layout_report.c_str()));
        }
    }
#endif
    controller->set_render_stats_source(&render_stats_source);
    if (!player_path.is_empty()) {
        Node* player_node = get_node_or_null(player_path);
        Node3D* player = Object::cast_to<Node3D>(player_node);
        cache_object(cached_player_id, player);
        if (player) {
            controller->set_player_position(convert::to_farlands(player->get_global_position()));
        }
    }
    update_environment();

    // Load world metadata if it exists, otherwise save initial metadata
    if (controller->world_metadata_exists()) {
        if (!controller->load_world_metadata()) {
            WARN_PRINT("Failed to load world metadata, using current defaults");
        }
    } else {
        controller->save_world_metadata();
    }

    ready_for_auto_update = true;
}

void ChunkManager::_enter_tree() {
    // The far field's presenter is an engine object, made here before any frame can switch
    // the mode on, so the material loads once on the main thread; the controller gets an
    // interface.
    auto far_presenter = std::make_unique<LodGridPresenter>();
    far_presenter->set_owner(this);
    far_presenter->ensure_material();
    controller->set_far_presenter(std::move(far_presenter));
    controller->set_render_stats_source(&render_stats_source);
    set_process(true);
    Ref<World3D> world = get_world_3d();
    if (world.is_valid()) {
        const Viewport* vp = get_viewport();  // the timing the device reports
        // ensure() points the device at this world, and the device re-points the
        // drawables it already holds: a chunk carried across a scene reload needs
        // nothing more here.
        render::install_device(RenderServices::ensure(world->get_scenario(), vp ? vp->get_viewport_rid() : RID()).device());
    }
}

void ChunkManager::_process(double delta) {
    if (!controller->get_auto_update()) return;
    Engine* engine = Engine::get_singleton();
    bool is_editor = engine && engine->is_editor_hint();
    if (is_editor && !controller->get_editor_enabled()) return;

    // The guard must be declared before the callback timer so it is destroyed
    // after it: the timer records its sample, then the capture reads the frame.
    FrameCaptureGuard frame_capture_guard = controller->begin_frame_capture(delta);
    ScopedTimer callback_timer(get_perf_timer(), TimerID::ChunkManagerProcess);

    godot::Vector3 player_pos;
    godot::Camera3D* cam = nullptr;
    if (is_editor) {
        // Editor preview: follow the editor's 3D viewport camera so toggling
        // editor_enabled generates the world around wherever the camera is.
        // The root viewport has no active camera in the editor (the 3D editor
        // camera lives in its own SubViewport), so a plain
        // get_viewport()->get_camera_3d() returns null and generation would
        // otherwise anchor at the world origin, deep underground.
        if (EditorInterface* editor = EditorInterface::get_singleton()) {
            if (SubViewport* viewport_3d = editor->get_editor_viewport_3d()) {
                cam = viewport_3d->get_camera_3d();
            }
        }
        if (cam) {
            player_pos = cam->get_global_position();
            cache_object(cached_camera_id, cam);
        } else {
            // No editor camera available (e.g. 2D view focused): fall back to
            // the player_position property (set in the scene, e.g. 0/280/0).
            cached_camera_id = 0;
            player_pos = convert::to_godot(controller->get_player_position());
        }
    } else {
        cam = Object::cast_to<godot::Camera3D>(get_viewport()->get_camera_3d());
        if (cam) {
            player_pos = cam->get_global_position();
            cache_object(cached_camera_id, cam);
        } else {
            Node3D* player = resolve_cached<Node3D>(cached_player_id);
            if (player) {
                player_pos = player->get_global_position();
            } else if (!player_path.is_empty()) {
                Node* player_node = get_node_or_null(player_path);
                Node3D* found = Object::cast_to<Node3D>(player_node);
                cache_object(cached_player_id, found);
                if (found) {
                    player_pos = found->get_global_position();
                }
            }
        }
    }

    // Extract camera frustum planes for frustum-prioritized chunk loading
    godot::Camera3D* cached_camera = resolve_cached<godot::Camera3D>(cached_camera_id);
    if (cached_camera) {
        godot::TypedArray<godot::Plane> frustum_planes = cached_camera->get_frustum();
        if (frustum_planes.size() >= 6) {
            std::array<farlands::Plane, 6> planes;
            for (int i = 0; i < 6; ++i) {
                planes[i] = convert::to_farlands(static_cast<godot::Plane>(frustum_planes[i]));
            }
            controller->update_frustum(planes);
        }
    } else {
        Node3D* player = resolve_cached<Node3D>(cached_player_id);
        if (player) {
            cam = Object::cast_to<godot::Camera3D>(player->get_node_or_null(NodePath("Camera3D")));
            if (cam) {
                cache_object(cached_camera_id, cam);
                godot::TypedArray<godot::Plane> frustum_planes = cam->get_frustum();
                if (frustum_planes.size() >= 6) {
                    std::array<farlands::Plane, 6> planes;
                    for (int i = 0; i < 6; ++i) {
                        planes[i] = convert::to_farlands(static_cast<godot::Plane>(frustum_planes[i]));
                    }
                    controller->update_frustum(planes);
                }
            }
        }
    }

    // Both world effects are measured from the camera, so the chunk cull boxes depend on
    // where it is. A no-op unless one is on or the camera moved a whole block since.
    {
        ScopedTimer world_cull_timer(get_perf_timer(), TimerID::WorldCull);
        controller->update_world_cull(convert::to_farlands(player_pos));
    }

    controller->update(delta, is_editor, convert::to_farlands(player_pos));
    {
        ScopedTimer environment_timer(get_perf_timer(), TimerID::EnvironmentUpdate);
        update_environment();
    }
}

void ChunkManager::_exit_tree() {
    ready_for_auto_update = false;
    cached_player_id = 0;
    cached_camera_id = 0;
    // Flush any dirty chunks while the world is still fully alive (all chunks
    // loaded, thread pool running, controller owned by this node). Without this,
    // edits made since the last 5s periodic flush are lost on quit. Blocking:
    // we must not let the process exit while background saves are outstanding.
    if (controller) {
        controller->flush_dirty_chunks(true, 5.0);
        // Region uploads run on the pool with the RenderingServer alive; drain
        // them here so a worker cannot wake up after the engine tears it down.
        controller->shutdown_mesh_uploads();
    }
}

// -------------------------------------------------------------------------
// _bind_methods
// -------------------------------------------------------------------------
int32_t ChunkManager::get_worker_count() const {
    if (!controller) return 0;
    const ThreadPool* pool = controller->get_thread_pool();
    return pool ? static_cast<int32_t>(pool->get_worker_count()) : 0;
}

Dictionary ChunkManager::get_pool_stats() const {
    Dictionary out;
    if (!controller) return out;
    const ThreadPool* pool = controller->get_thread_pool();
    if (!pool) return out;
    const ThreadPool::Stats stats = pool->get_stats();
    out["steals"] = static_cast<int64_t>(stats.steals);
    out["idle_ms_with_work"] = static_cast<double>(stats.idle_ns_with_work) / 1.0e6;
    out["idle_episodes_with_work"] = static_cast<int64_t>(stats.idle_episodes_with_work);
    out["idle_ms_no_work"] = static_cast<double>(stats.idle_ns_no_work) / 1.0e6;
    out["idle_episodes_no_work"] = static_cast<int64_t>(stats.idle_episodes_no_work);
    out["queue_size"] = static_cast<int64_t>(pool->get_queue_size());
    // Per-class worker occupancy. The fill's total pool cost is one number;
    // these split it so the non-generation residual is attributable instead of
    // inferred from a stale mesh estimate.
    for (size_t i = 0; i < kPoolTaskClassCount; ++i) {
        const PoolTaskClass cls = static_cast<PoolTaskClass>(i);
        const ThreadPool::ClassStats& cls_stats = stats.classes[i];
        const String name = pool_task_class_name(cls);
        out[name + String("_ms")] = static_cast<double>(cls_stats.busy_ns) / 1.0e6;
        out[name + String("_tasks")] = static_cast<int64_t>(cls_stats.tasks);
    }
    return out;
}

void ChunkManager::_bind_methods() {
    // Non-property API (manual — each has unique signatures)
    ClassDB::bind_method(D_METHOD("engine_build_stamp"), &ChunkManager::engine_build_stamp);
    ClassDB::bind_method(D_METHOD("get_chunk_size"), &ChunkManager::get_chunk_size);
    ClassDB::bind_method(D_METHOD("get_world_slices"), &ChunkManager::get_world_slices);
    ClassDB::bind_method(D_METHOD("update_chunks"), &ChunkManager::update_chunks);
    ClassDB::bind_method(D_METHOD("generate_chunk", "chunk_x", "chunk_y", "chunk_z"), &ChunkManager::generate_chunk);
    ClassDB::bind_method(D_METHOD("unload_chunk", "chunk_x", "chunk_y", "chunk_z"), &ChunkManager::unload_chunk);
    ClassDB::bind_method(D_METHOD("get_performance_report"), &ChunkManager::get_performance_report);
    ClassDB::bind_method(D_METHOD("get_chunk_storage_histogram"), &ChunkManager::get_chunk_storage_histogram);
    ClassDB::bind_method(D_METHOD("get_worker_count"), &ChunkManager::get_worker_count);
    ClassDB::bind_method(D_METHOD("get_pool_stats"), &ChunkManager::get_pool_stats);
    ClassDB::bind_method(D_METHOD("get_light_profile_report"), &ChunkManager::get_light_profile_report);
    ClassDB::bind_method(D_METHOD("get_generation_path_report"), &ChunkManager::get_generation_path_report);
    ClassDB::bind_method(D_METHOD("get_install_profile_report"), &ChunkManager::get_install_profile_report);
    ClassDB::bind_method(D_METHOD("get_slow_frame_report", "frames", "slow_frame_ms"),
                         &ChunkManager::get_slow_frame_report);
    ClassDB::bind_method(D_METHOD("set_chunk_scenario", "chunk_x", "chunk_y", "chunk_z"), &ChunkManager::set_chunk_scenario);
    ClassDB::bind_method(D_METHOD("clear_editor_chunks"), &ChunkManager::clear_editor_chunks);
    ClassDB::bind_method(D_METHOD("raycast_from_camera", "max_distance"), &ChunkManager::raycast_from_camera);
    ClassDB::bind_method(D_METHOD("raycast", "origin", "direction", "max_distance"),
                         &ChunkManager::raycast);
    ClassDB::bind_method(D_METHOD("set_block", "world_x", "world_y", "world_z", "block_id"), &ChunkManager::set_block);
    ClassDB::bind_method(D_METHOD("set_water_wake_radius", "radius"), &ChunkManager::set_water_wake_radius);
    ClassDB::bind_method(D_METHOD("get_block", "world_x", "world_y", "world_z"), &ChunkManager::get_block);
    ClassDB::bind_method(D_METHOD("get_block_name", "block_id"), &ChunkManager::get_block_name);
    ClassDB::bind_method(D_METHOD("get_light_at", "world_x", "world_y", "world_z"), &ChunkManager::get_light_at);
    ClassDB::bind_method(D_METHOD("apply_item_lighting", "material"), &ChunkManager::apply_item_lighting);
    ClassDB::bind_method(D_METHOD("set_entity_lights", "positions", "item_ids"),
                         &ChunkManager::set_entity_lights);
    ClassDB::bind_method(D_METHOD("get_body_sky_warmth"), &ChunkManager::get_body_sky_warmth);
    ClassDB::bind_method(D_METHOD("get_selection_boxes", "block_id"), &ChunkManager::get_selection_boxes);
    ClassDB::bind_method(D_METHOD("get_selection_boxes_at", "block_id", "world_x", "world_y", "world_z"),
                         &ChunkManager::get_selection_boxes_at);
#ifdef DEBUG_ENABLED
    ClassDB::bind_method(D_METHOD("debug_crash_for_test"), &ChunkManager::debug_crash_for_test);
    ClassDB::bind_method(D_METHOD("debug_multimesh_layout_ok"), &ChunkManager::debug_multimesh_layout_ok);
#endif
    ClassDB::bind_method(D_METHOD("find_biome", "biome_name", "center_x", "center_z", "max_radius"), &ChunkManager::find_biome);
    ClassDB::bind_method(D_METHOD("get_biome_search_radius"), &ChunkManager::get_biome_search_radius);
    ClassDB::bind_method(D_METHOD("make_biome_search"), &ChunkManager::make_biome_search);
    ClassDB::bind_method(D_METHOD("make_mob_body"), &ChunkManager::make_mob_body);
    ClassDB::bind_method(D_METHOD("get_biome_at", "world_x", "world_z"), &ChunkManager::get_biome_at);
    ClassDB::bind_method(D_METHOD("get_process_clock"), &ChunkManager::get_process_clock);
    ClassDB::bind_method(D_METHOD("inspect_schematic", "bytes", "options"),
                         &ChunkManager::inspect_schematic, DEFVAL(Dictionary()));
    ClassDB::bind_method(D_METHOD("preview_schematic", "bytes", "origin_x", "origin_y", "origin_z",
                                  "options"),
                         &ChunkManager::preview_schematic, DEFVAL(Dictionary()));
    ClassDB::bind_method(D_METHOD("paste_schematic", "bytes", "origin_x", "origin_y", "origin_z", "options"),
                         &ChunkManager::paste_schematic, DEFVAL(Dictionary()));
    ClassDB::bind_method(D_METHOD("undo_paste"), &ChunkManager::undo_paste);
    ClassDB::bind_method(D_METHOD("get_pending_paste"), &ChunkManager::get_pending_paste);
    ClassDB::bind_method(D_METHOD("take_paste_completion"), &ChunkManager::take_paste_completion);
    ClassDB::bind_method(D_METHOD("paste_undo_cells"), &ChunkManager::paste_undo_cells);
    ClassDB::bind_method(D_METHOD("resolve_voxel_collision", "position", "motion", "size"), &ChunkManager::resolve_voxel_collision);
    ClassDB::bind_method(D_METHOD("contacts_for_points", "points", "radius"), &ChunkManager::contacts_for_points);
    ClassDB::bind_method(D_METHOD("turned_boxes_contact", "centre", "offsets", "halves", "basis"), &ChunkManager::turned_boxes_contact);
    ClassDB::bind_method(D_METHOD("solve_item_pairs", "bodies", "delta"), &ChunkManager::solve_item_pairs);
    ClassDB::bind_method(D_METHOD("solve_item_bodies", "bodies", "delta"), &ChunkManager::solve_item_bodies);
    ClassDB::bind_method(
        D_METHOD("request_path", "from", "to", "max_expansions", "max_ms", "body_height"),
        &ChunkManager::request_path, DEFVAL(20000), DEFVAL(32.0), DEFVAL(1.8));
    ClassDB::bind_method(D_METHOD("poll_paths"), &ChunkManager::poll_paths);
    ClassDB::bind_method(D_METHOD("flow_route", "goal", "from", "count", "body_height"),
                         &ChunkManager::flow_route, DEFVAL(8), DEFVAL(1.8));
    ClassDB::bind_method(D_METHOD("get_flow_stats"), &ChunkManager::get_flow_stats);
    ClassDB::bind_method(D_METHOD("get_path_stats"), &ChunkManager::get_path_stats);
    ClassDB::bind_method(D_METHOD("get_fluid_stats"), &ChunkManager::get_fluid_stats);
    ClassDB::bind_method(D_METHOD("get_generation_stats"), &ChunkManager::get_generation_stats);
    ClassDB::bind_method(D_METHOD("reset_generation_stats"), &ChunkManager::reset_generation_stats);
    ClassDB::bind_method(D_METHOD("get_texture_layer_info", "texture_name"), &ChunkManager::get_texture_layer_info);
    ClassDB::bind_method(D_METHOD("get_texture_layer_image", "texture_name"), &ChunkManager::get_texture_layer_image);
    ClassDB::bind_method(D_METHOD("fit_texture_frame", "texture_name", "frame"), &ChunkManager::fit_texture_frame);
    ClassDB::bind_method(D_METHOD("push_texture_frame", "texture_name", "frame"), &ChunkManager::push_texture_frame);
    ClassDB::bind_method(D_METHOD("restore_texture_layer", "texture_name"), &ChunkManager::restore_texture_layer);
    ClassDB::bind_method(D_METHOD("get_pending_paths"), &ChunkManager::get_pending_paths);

    ClassDB::bind_method(D_METHOD("save_world_metadata"), &ChunkManager::save_world_metadata);
    ClassDB::bind_method(D_METHOD("load_world_metadata"), &ChunkManager::load_world_metadata);
    ClassDB::bind_method(D_METHOD("world_metadata_exists"), &ChunkManager::world_metadata_exists);
    ClassDB::bind_method(D_METHOD("flush_dirty_chunks"), &ChunkManager::flush_dirty_chunks);

ClassDB::bind_method(D_METHOD("set_time", "time"), &ChunkManager::set_time);
ClassDB::bind_method(D_METHOD("get_time"), &ChunkManager::get_time);
ClassDB::bind_method(D_METHOD("toggle_day_night_cycle"), &ChunkManager::toggle_day_night_cycle);
ClassDB::bind_method(D_METHOD("get_default_day_duration"), &ChunkManager::get_default_day_duration);
ClassDB::bind_method(D_METHOD("get_min_day_duration"), &ChunkManager::get_min_day_duration);
ClassDB::bind_method(D_METHOD("get_sun_direction"), &ChunkManager::get_sun_direction);

    // Block ID constants (exposed to GDScript so block types can be referenced without hardcoding)
#define BIND_BLOCK_CONSTANT(name, id) ClassDB::bind_integer_constant("ChunkManager", "", #name, id)
    BIND_BLOCK_CONSTANT(BLOCK_AIR,           BlockIDs::AIR);
    BIND_BLOCK_CONSTANT(BLOCK_STONE,         BlockIDs::STONE);
    BIND_BLOCK_CONSTANT(BLOCK_DIRT,          BlockIDs::DIRT);
    BIND_BLOCK_CONSTANT(BLOCK_GRASS,         BlockIDs::GRASS);
    BIND_BLOCK_CONSTANT(BLOCK_SAND,          BlockIDs::SAND);
    BIND_BLOCK_CONSTANT(BLOCK_SURFACE_WATER, BlockIDs::SURFACE_WATER);
    BIND_BLOCK_CONSTANT(BLOCK_SURFACE_LAVA,  BlockIDs::SURFACE_LAVA);
    BIND_BLOCK_CONSTANT(BLOCK_SURFACE_ACID,  BlockIDs::SURFACE_ACID);
    BIND_BLOCK_CONSTANT(BLOCK_WATER,         BlockIDs::WATER);
    BIND_BLOCK_CONSTANT(BLOCK_WOOD,          BlockIDs::WOOD);
    BIND_BLOCK_CONSTANT(BLOCK_LEAVES,        BlockIDs::LEAVES);
    BIND_BLOCK_CONSTANT(BLOCK_BEDROCK,       BlockIDs::BEDROCK);
    BIND_BLOCK_CONSTANT(BLOCK_MUD,           BlockIDs::MUD);
    BIND_BLOCK_CONSTANT(BLOCK_WET_SAND,      BlockIDs::WET_SAND);
    BIND_BLOCK_CONSTANT(BLOCK_MUD_FULL,      BlockIDs::MUD_FULL);
    BIND_BLOCK_CONSTANT(BLOCK_WET_SAND_FULL, BlockIDs::WET_SAND_FULL);
    BIND_BLOCK_CONSTANT(BLOCK_LIGHT_BLOCK,   BlockIDs::LIGHT_BLOCK);
    BIND_BLOCK_CONSTANT(BLOCK_LIGHT_RED,     BlockIDs::LIGHT_RED);
    BIND_BLOCK_CONSTANT(BLOCK_LIGHT_GREEN,   BlockIDs::LIGHT_GREEN);
    BIND_BLOCK_CONSTANT(BLOCK_LIGHT_BLUE,    BlockIDs::LIGHT_BLUE);
#undef BIND_BLOCK_CONSTANT

    // Editor properties: each macro emits the getter, setter, and ADD_PROPERTY line.
    // type   = Godot Variant type
    // base   = property name (also used to build get_*/set_* method names)
    // param  = D_METHOD parameter name for the setter
#define BIND_PROP(type, base, param) \
    ClassDB::bind_method(D_METHOD("set_" #base, param), &ChunkManager::set_##base); \
    ClassDB::bind_method(D_METHOD("get_" #base), &ChunkManager::get_##base); \
    ADD_PROPERTY(PropertyInfo(type, #base), "set_" #base, "get_" #base)

// Same, but registered without PROPERTY_USAGE_STORAGE: the property is live in
// the inspector and from GDScript, and the scene saver will not write it. For
// STATE THAT IS NOT A WORLD SETTING — a scene save with such a property set
// bakes it into Main.tscn, and every later boot (and every measurement run)
// then starts in that state.
#define BIND_PROP_VOLATILE(type, base, param) \
    ClassDB::bind_method(D_METHOD("set_" #base, param), &ChunkManager::set_##base); \
    ClassDB::bind_method(D_METHOD("get_" #base), &ChunkManager::get_##base); \
    ADD_PROPERTY(PropertyInfo(type, #base, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR), "set_" #base, "get_" #base)

    BIND_PROP(Variant::INT,     seed,                      "seed");
    BIND_PROP(Variant::INT,     render_distance,           "distance");
    BIND_PROP(Variant::NODE_PATH, player_path,             "path");
    BIND_PROP(Variant::VECTOR3, player_position,           "position");
    BIND_PROP(Variant::BOOL,    auto_update,               "enabled");
    BIND_PROP(Variant::FLOAT,   sea_level,                 "level");
    ClassDB::bind_method(D_METHOD("set_biome_size", "size"), &ChunkManager::set_biome_size);
    ClassDB::bind_method(D_METHOD("get_biome_size"), &ChunkManager::get_biome_size);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "biome_size", PROPERTY_HINT_RANGE, "0.25,4.0,0.05"), "set_biome_size", "get_biome_size");
    // The squish test toggle: does not persist, and changing it only affects
    // chunks generated afterwards (callers regenerate through
    // clear_editor_chunks() when they want the change applied to the world).
    // VOLATILE as well as unstored in world.meta: the default binding let a
    // scene save with the toggle on write `squish_enabled = true` into
    // Main.tscn, and every boot after that came up squished — which is how a
    // probe run labelled "off" was actually the squished world.
    BIND_PROP_VOLATILE(Variant::BOOL, squish_enabled,       "enabled");
    BIND_PROP_VOLATILE(Variant::INT,  squish_slice,         "slice");
    BIND_PROP_VOLATILE(Variant::INT,  squish_span,          "slices");
    BIND_PROP(Variant::BOOL,    editor_enabled,            "enabled");
    BIND_PROP(Variant::INT,     editor_render_distance,    "distance");
BIND_PROP(Variant::BOOL, smooth_lighting, "enabled");
    ClassDB::bind_method(D_METHOD("set_world_bend", "enabled", "amount", "radius", "rise"),
                         &ChunkManager::set_world_bend);
    ClassDB::bind_method(D_METHOD("set_world_horizon", "enabled", "radius"),
                         &ChunkManager::set_world_horizon);
    ClassDB::bind_method(D_METHOD("has_pending_mesh_work"), &ChunkManager::has_pending_mesh_work);
    ClassDB::bind_method(D_METHOD("is_fill_settled"), &ChunkManager::is_fill_settled);
    ClassDB::bind_method(D_METHOD("get_stream_snapshot"), &ChunkManager::get_stream_snapshot);
    ClassDB::bind_method(D_METHOD("get_pending_chunk_mesh_count"), &ChunkManager::get_pending_chunk_mesh_count);
    ClassDB::bind_method(D_METHOD("get_visible_pending_chunk_mesh_count"), &ChunkManager::get_visible_pending_chunk_mesh_count);
    ClassDB::bind_method(D_METHOD("get_visible_pending_lod_split"), &ChunkManager::get_visible_pending_lod_split);
    ClassDB::bind_method(D_METHOD("get_pending_far_geometry"), &ChunkManager::get_pending_far_geometry);
    ClassDB::bind_method(D_METHOD("get_visible_far_holes", "eye"), &ChunkManager::get_visible_far_holes);
    ClassDB::bind_method(D_METHOD("get_visible_far_holes_screen", "camera", "projection", "viewport"), &ChunkManager::get_visible_far_holes_screen);
    ClassDB::bind_method(D_METHOD("get_pending_mesh_reasons"), &ChunkManager::get_pending_mesh_reasons);
    ClassDB::bind_method(D_METHOD("get_mesh_pop_outcomes"), &ChunkManager::get_mesh_pop_outcomes);
    ClassDB::bind_method(D_METHOD("get_mesh_rebuild_budget"), &ChunkManager::get_mesh_rebuild_budget);
    ClassDB::bind_method(D_METHOD("get_mesh_queue_stop_counts_view"), &ChunkManager::get_mesh_queue_stop_counts_view);
    ClassDB::bind_method(D_METHOD("get_mesh_queue_stop_counts_backlog"), &ChunkManager::get_mesh_queue_stop_counts_backlog);
    ClassDB::bind_method(D_METHOD("get_mesh_queue_builds"), &ChunkManager::get_mesh_queue_builds);
    ClassDB::bind_method(D_METHOD("get_mesh_queue_rejects"), &ChunkManager::get_mesh_queue_rejects);
    ClassDB::bind_method(D_METHOD("get_region_spike_stats"), &ChunkManager::get_region_spike_stats);
    ClassDB::bind_method(D_METHOD("sim_parity", "ticks"), &ChunkManager::sim_parity);
    ClassDB::bind_method(D_METHOD("set_lod_distance", "distance"), &ChunkManager::set_lod_distance);
    ClassDB::bind_method(D_METHOD("get_lod_distance"), &ChunkManager::get_lod_distance);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "lod_distance", PROPERTY_HINT_RANGE, "0,64,1"), "set_lod_distance", "get_lod_distance");
    ClassDB::bind_method(D_METHOD("set_lod_detail_level", "level"), &ChunkManager::set_lod_detail_level);
    ClassDB::bind_method(D_METHOD("get_lod_detail_level"), &ChunkManager::get_lod_detail_level);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lod_detail_level", PROPERTY_HINT_RANGE, "0.125,1.0,0.005"), "set_lod_detail_level", "get_lod_detail_level");
    ClassDB::bind_method(D_METHOD("set_far_lod_distance", "distance"), &ChunkManager::set_far_lod_distance);
    ClassDB::bind_method(D_METHOD("get_far_lod_distance"), &ChunkManager::get_far_lod_distance);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "far_lod_distance", PROPERTY_HINT_RANGE, "0,64,1"), "set_far_lod_distance", "get_far_lod_distance");
    // The seed-grid far mode (docs/lod-modes.md). Off by default: when it is off
    // no tile exists, so a settings reset leaves the world as it was.
    BIND_PROP(Variant::BOOL,    lod_grid_enabled,          "enabled");
    ClassDB::bind_method(D_METHOD("set_lod_grid_spacing", "blocks"), &ChunkManager::set_lod_grid_spacing);
    ClassDB::bind_method(D_METHOD("get_lod_grid_spacing"), &ChunkManager::get_lod_grid_spacing);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "lod_grid_spacing", PROPERTY_HINT_RANGE, "4,256,4"), "set_lod_grid_spacing", "get_lod_grid_spacing");
    ClassDB::bind_method(D_METHOD("set_lod_grid_rings", "rings"), &ChunkManager::set_lod_grid_rings);
    ClassDB::bind_method(D_METHOD("get_lod_grid_rings"), &ChunkManager::get_lod_grid_rings);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "lod_grid_rings", PROPERTY_HINT_RANGE, "1,8,1"), "set_lod_grid_rings", "get_lod_grid_rings");
    ClassDB::bind_method(D_METHOD("set_lod_grid_outer_rings", "rings"),
                         &ChunkManager::set_lod_grid_outer_rings);
    ClassDB::bind_method(D_METHOD("get_lod_grid_outer_rings"),
                         &ChunkManager::get_lod_grid_outer_rings);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "lod_grid_outer_rings", PROPERTY_HINT_RANGE, "0,100,1"),
                 "set_lod_grid_outer_rings", "get_lod_grid_outer_rings");
    ClassDB::bind_method(D_METHOD("get_lod_grid_stats"), &ChunkManager::get_lod_grid_stats);
    ClassDB::bind_method(D_METHOD("debug_lod_grid_column", "x", "z"),
                         &ChunkManager::debug_lod_grid_column);
    ClassDB::bind_method(D_METHOD("debug_lod_grid_water"), &ChunkManager::debug_lod_grid_water);
    ClassDB::bind_method(D_METHOD("set_far_lod_detail_level", "level"), &ChunkManager::set_far_lod_detail_level);
    ClassDB::bind_method(D_METHOD("get_far_lod_detail_level"), &ChunkManager::get_far_lod_detail_level);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "far_lod_detail_level", PROPERTY_HINT_RANGE, "0.125,1.0,0.005"), "set_far_lod_detail_level", "get_far_lod_detail_level");
    BIND_PROP(Variant::BOOL,    player_light_enabled,      "enabled");
    BIND_PROP(Variant::INT,     player_light_level,        "level");
    BIND_PROP(Variant::COLOR,   player_light_color,        "color");
BIND_PROP(Variant::FLOAT, day_time, "time");
    BIND_PROP(Variant::BOOL,    day_night_cycle_enabled,   "enabled");
    BIND_PROP(Variant::FLOAT,   day_duration,              "duration");
    BIND_PROP(Variant::FLOAT,   day_sky_intensity,         "intensity");
    BIND_PROP(Variant::FLOAT,   night_sky_intensity,       "intensity");
    BIND_PROP(Variant::COLOR,   day_sky_color,             "color");
    BIND_PROP(Variant::COLOR,   night_sky_color,           "color");
    BIND_PROP(Variant::COLOR,   day_zenith_color,          "color");
    BIND_PROP(Variant::COLOR,   night_zenith_color,        "color");
    BIND_PROP(Variant::COLOR,   day_horizon_color,         "color");
    BIND_PROP(Variant::COLOR,   night_horizon_color,       "color");
    BIND_PROP(Variant::FLOAT,   contrast,                  "value");
    BIND_PROP(Variant::FLOAT,   saturation,                "value");
    BIND_PROP(Variant::COLOR,   ao_color,                  "color");
    BIND_PROP(Variant::FLOAT,   ao_strength,               "strength");
    BIND_PROP(Variant::COLOR,   darkness_color,            "color");
    BIND_PROP(Variant::FLOAT,   fog_density,               "density");
    ClassDB::bind_method(D_METHOD("set_fog_mode", "mode"), &ChunkManager::set_fog_mode);
    ClassDB::bind_method(D_METHOD("get_fog_mode"), &ChunkManager::get_fog_mode);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "fog_mode", PROPERTY_HINT_ENUM, "Disabled:0,Edge:1,Linear:2,Exponential:3"), "set_fog_mode", "get_fog_mode");
    BIND_PROP(Variant::BOOL,    mipmaps_enabled,            "enabled");
    ClassDB::bind_method(D_METHOD("set_mipmap_bias", "bias"), &ChunkManager::set_mipmap_bias);
    ClassDB::bind_method(D_METHOD("get_mipmap_bias"), &ChunkManager::get_mipmap_bias);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mipmap_bias", PROPERTY_HINT_RANGE, "-4.0,4.0,0.01"), "set_mipmap_bias", "get_mipmap_bias");
    BIND_PROP(Variant::BOOL,    textures_enabled,           "enabled");
    ClassDB::bind_method(D_METHOD("set_compression_enabled", "enabled"), &ChunkManager::set_compression_enabled);
    ClassDB::bind_method(D_METHOD("get_compression_enabled"), &ChunkManager::get_compression_enabled);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "compression_enabled"), "set_compression_enabled", "get_compression_enabled");
    BIND_PROP(Variant::BOOL,    vegetation_enabled,         "enabled");
    ClassDB::bind_method(D_METHOD("set_move_speed_multiplier", "multiplier"), &ChunkManager::set_move_speed_multiplier);
    ClassDB::bind_method(D_METHOD("get_move_speed_multiplier"), &ChunkManager::get_move_speed_multiplier);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "move_speed_multiplier", PROPERTY_HINT_RANGE, "0.1,16.0,0.1"), "set_move_speed_multiplier", "get_move_speed_multiplier");
#undef BIND_PROP
}
