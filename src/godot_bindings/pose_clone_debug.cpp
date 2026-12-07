#include "godot_bindings/pose_clone_debug.hpp"

#include "godot_bindings/nav_route_cache.hpp"

#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/multi_mesh.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/basis.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
const Color kPathColorRaw(1.0F, 0.22F, 0.12F, 0.40F);
const Color kPathColorWaypoints(0.25F, 1.0F, 0.4F, 0.5F);
const Color kPathColorPartial(1.0F, 0.72F, 0.15F, 0.5F);
const Color kMarkerColor(1.0F, 0.15F, 0.15F);
} // namespace

void PoseCloneDebug::_bind_methods() {
    ClassDB::bind_method(D_METHOD("spawn"), &PoseCloneDebug::spawn);
    ClassDB::bind_method(D_METHOD("despawn"), &PoseCloneDebug::despawn);
    ClassDB::bind_method(D_METHOD("print_pivots", "model"), &PoseCloneDebug::print_pivots);

    ClassDB::bind_method(D_METHOD("get_clone"), &PoseCloneDebug::get_clone);
    ClassDB::bind_method(D_METHOD("get_overlay"), &PoseCloneDebug::get_overlay);
    ClassDB::bind_method(D_METHOD("get_path_job"), &PoseCloneDebug::get_path_job);
    ClassDB::bind_method(D_METHOD("get_path_nodes"), &PoseCloneDebug::get_path_nodes);
    ClassDB::bind_method(D_METHOD("get_path_waypoints"), &PoseCloneDebug::get_path_waypoints);
    ClassDB::bind_method(D_METHOD("get_path_truncated"), &PoseCloneDebug::get_path_truncated);
    ClassDB::bind_method(D_METHOD("get_show_waypoints"), &PoseCloneDebug::get_show_waypoints);

    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "clone", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "Node3D"),
                 "", "get_clone");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_waypoints"), "", "get_show_waypoints");
}

void PoseCloneDebug::load_clone_assets() {
    if (player_scene_.is_valid()) return;
    ResourceLoader* loader = ResourceLoader::get_singleton();
    if (loader == nullptr) return;
    player_scene_ = Ref<PackedScene>(Object::cast_to<PackedScene>(
        loader->load(String("res://assets/models/player_model.tscn")).ptr()));
    pivot_shader_ = Ref<Shader>(Object::cast_to<Shader>(
        loader->load(String("res://assets/shaders/pose_pivot_marker.gdshader")).ptr()));
    dummy_script_ = Ref<Script>(
        Object::cast_to<Script>(loader->load(String("res://scripts/dummy.gd")).ptr()));
}

void PoseCloneDebug::_unhandled_input(const Ref<InputEvent>& event) {
    if (!event.is_valid()) return;
    Input* input = Input::get_singleton();
    if (event->is_action_pressed(StringName(kPathAction), false) && !event->is_echo()) {
        // P with F3 held is the debug screen's report page, the same way B with F3 held is the
        // chunk borders': the combo belongs to the screen.
        if (input != nullptr && input->is_key_pressed(Key::KEY_F3)) return;
        if (input == nullptr || input->get_mouse_mode() != Input::MOUSE_MODE_CAPTURED) return;
        plan_path();
        return;
    }
    if (event->is_action_pressed(StringName(kPathToggleAction), false) && !event->is_echo()) {
        if (path_nodes_.is_empty() && path_waypoints_.is_empty()) return;
        show_waypoints_ = !show_waypoints_;
        rebuild_overlay();
    }
}

void PoseCloneDebug::_process(double /*delta*/) {
    // The planner runs on a worker thread, so results are polled each frame and matched by job id.
    if (path_job_ == 0) return;
    Node* manager = chunk_manager();
    if (manager == nullptr) {
        path_job_ = 0;
        return;
    }
    NavRouteCache::poll(manager);
    const Dictionary result = NavRouteCache::take(path_job_);
    if (result.is_empty()) return;
    path_job_ = 0;
    path_nodes_ = result.get("nodes", PackedVector3Array());
    path_waypoints_ = result.get("waypoints", PackedVector3Array());
    path_truncated_ = bool(result.get("truncated", false));
    show_waypoints_ = false;
    rebuild_overlay();
    String detail;
    if (!bool(result.get("found", false))) {
        detail = String("  error=\"") + String(result.get("error", "")) + "\"";
    }
    // cells vs locks is the in-game read cost: one shard lock per chunk visited, not per block
    // classified.
    String line("Path: found=");
    line += UtilityFunctions::str(result.get("found", false));
    line += " truncated=";
    line += UtilityFunctions::str(result.get("truncated", false));
    line += " timed_out=";
    line += UtilityFunctions::str(result.get("time_exhausted", false));
    line += " grid=";
    line += String::num_int64(path_nodes_.size());
    line += " waypoints=";
    line += String::num_int64(path_waypoints_.size());
    line += " expansions=";
    line += String::num_int64(int64_t(result.get("expansions", 0)));
    line += " columns=";
    line += String::num_int64(int64_t(result.get("columns", 0)));
    line += " cells=";
    line += String::num_int64(int64_t(result.get("cells", 0)));
    line += " locks=";
    line += String::num_int64(int64_t(result.get("locks", 0)));
    line += " ";
    line += String::num(double(result.get("ms", 0.0)), 2);
    line += " ms";
    line += detail;
    UtilityFunctions::print(line);
}

Node* PoseCloneDebug::chunk_manager() const {
    SceneTree* tree = get_tree();
    Node* scene_root = tree != nullptr ? tree->get_current_scene() : nullptr;
    if (scene_root == nullptr) return nullptr;
    return scene_root->get_node_or_null(NodePath("ChunkManager"));
}

void PoseCloneDebug::plan_path() {
    Node* manager = chunk_manager();
    if (manager == nullptr) return;
    // Second press clears the route.
    if (path_job_ != 0 || overlay_ != nullptr) {
        clear_path();
        return;
    }
    if (clone_ == nullptr) {
        UtilityFunctions::print(String("Path: use a dummy spawn egg first"));
        return;
    }
    if (!manager->has_method("request_path")) {
        UtilityFunctions::print(String("Path: planner binding not available"));
        return;
    }
    SceneTree* tree = get_tree();
    Node* scene_root = tree != nullptr ? tree->get_current_scene() : nullptr;
    Node3D* player = scene_root != nullptr
                         ? Object::cast_to<Node3D>(scene_root->get_node_or_null(NodePath("Player")))
                         : nullptr;
    if (player == nullptr) return;
    path_job_ = int32_t(int64_t(manager->call("request_path", clone_->get_global_position(),
                                              player->get_global_position())));
    String planning("Path: planning ");
    planning += UtilityFunctions::str(clone_->get_global_position());
    planning += " -> ";
    planning += UtilityFunctions::str(player->get_global_position());
    planning += " (job ";
    planning += String::num_int64(path_job_);
    planning += ")";
    UtilityFunctions::print(planning);
}

void PoseCloneDebug::clear_path() {
    path_job_ = 0;
    path_nodes_.clear();
    path_waypoints_.clear();
    path_truncated_ = false;
    if (overlay_ != nullptr) {
        overlay_->queue_free();
        overlay_ = nullptr;
        overlay_material_.unref();
    }
}

void PoseCloneDebug::rebuild_overlay() {
    const PackedVector3Array points = show_waypoints_ ? path_waypoints_ : path_nodes_;
    if (points.is_empty()) {
        clear_path();
        return;
    }
    SceneTree* tree = get_tree();
    Node* scene_root = tree != nullptr ? tree->get_current_scene() : nullptr;
    if (scene_root == nullptr) return;
    if (overlay_ == nullptr) {
        overlay_ = memnew(MultiMeshInstance3D);
        overlay_->set_name(StringName("PathOverlay"));
        Ref<MultiMesh> overlay_mesh;
        overlay_mesh.instantiate();
        overlay_mesh->set_transform_format(MultiMesh::TRANSFORM_3D);
        Ref<BoxMesh> cube;
        cube.instantiate();
        cube->set_size(Vector3(1.0, 1.0, 1.0) * 1.02);
        overlay_material_.instantiate();
        overlay_material_->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
        overlay_material_->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
        // Three settings for one symptom: a route marker that faded in and out as you turned. A
        // MultiMesh draws every cell in ONE call, so alpha MIXING has no order to work with --
        // each cube's far faces mix over its near ones, and which of them is "near" depends on the
        // camera. Additive blending only ever adds light, so it has no order at all.
        overlay_material_->set_blend_mode(BaseMaterial3D::BLEND_MODE_ADD);
        overlay_material_->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
        // Depth test OFF so a marker inside a hill is still readable, and depth writing OFF so the
        // cells don't hide each other.
        overlay_material_->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);
        overlay_material_->set_depth_draw_mode(BaseMaterial3D::DEPTH_DRAW_DISABLED);
        cube->set_material(overlay_material_);
        overlay_mesh->set_mesh(cube);
        overlay_->set_multimesh(overlay_mesh);
        scene_root->add_child(overlay_);
    }
    if (path_truncated_) {
        overlay_material_->set_albedo(kPathColorPartial);
    } else {
        overlay_material_->set_albedo(show_waypoints_ ? kPathColorWaypoints : kPathColorRaw);
    }
    Ref<MultiMesh> multimesh = overlay_->get_multimesh();
    if (!multimesh.is_valid()) return;
    multimesh->set_instance_count(static_cast<int32_t>(points.size()));
    for (int64_t i = 0; i < points.size(); ++i) {
        // Nodes are block cells; the cube is centred on the cell.
        const Vector3 cell = points[i];
        multimesh->set_instance_transform(
            i, Transform3D(Basis(), cell + Vector3(0.5, 0.5, 0.5)));
    }
    String built("Path overlay: ");
    built += String::num_int64(points.size());
    built += " ";
    built += String(show_waypoints_ ? "waypoint" : "grid");
    built += " cubes";
    built += String(path_truncated_ ? " (partial - budget ran out)" : "");
    UtilityFunctions::print(built);
}

void PoseCloneDebug::spawn() {
    if (clone_ != nullptr) despawn();
    spawn_at_aim();
}

void PoseCloneDebug::spawn_at_aim() {
    SceneTree* tree = get_tree();
    Node* scene_root = tree != nullptr ? tree->get_current_scene() : nullptr;
    if (scene_root == nullptr) return;
    Node* manager = scene_root->get_node_or_null(NodePath("ChunkManager"));
    if (manager == nullptr || !manager->has_method("raycast_from_camera")) return;

    const Dictionary hit = manager->call("raycast_from_camera", 10.0);
    if (!bool(hit.get("success", false))) return;

    // Aimed block cell (integers); the clone's feet rest on the highest solid block at that x/z, so
    // it stands on top of whatever column was aimed at.
    const Vector3 at = hit["position"];
    const int32_t bx = static_cast<int32_t>(at.x);
    const int32_t by = static_cast<int32_t>(at.y);
    const int32_t bz = static_cast<int32_t>(at.z);
    int32_t feet_y = by + 1;
    while (feet_y < 1024 && int64_t(manager->call("get_block", bx, feet_y, bz)) != 0) ++feet_y;

    load_clone_assets();
    Node3D* host = memnew(Node3D);
    host->set_name(StringName("PoseClone"));
    // The dummy is a physics body (dummy.gd: vanilla gravity/drag + knockback), so left-clicking it
    // in game punches it instead of mining the block behind. PlayerController finds it through the
    // pose_clone group.
    host->set_script(dummy_script_);
    host->add_to_group(StringName("pose_clone"));
    // Position BEFORE add_child: dummy.gd's _ready snapshots this as its tick position, and the
    // interpolation then renders around it every frame.
    host->set_position(Vector3(bx + 0.5, static_cast<double>(feet_y), bz + 0.5));
    scene_root->add_child(host);
    clone_ = host;

    if (player_scene_.is_valid()) {
        Node* model_node = player_scene_->instantiate();
        Node3D* model = Object::cast_to<Node3D>(model_node);
        if (model != nullptr) {
            model->set_transform(clone_model_transform());
            // Frozen on purpose: skip_head_look stops the body's clip player, so the clone plays
            // neither the idle nor the run, and its head never tracks either.
            model->set(StringName("skip_head_look"), true);
            host->add_child(model);
            add_pivot_markers(model);
            print_pivots(model);
        }
    }
    String spawned("Pose clone spawned at ");
    spawned += UtilityFunctions::str(host->get_global_position());
    spawned += " (top of block ";
    spawned += String::num_int64(bx);
    spawned += ",";
    spawned += String::num_int64(by);
    spawned += ",";
    spawned += String::num_int64(bz);
    spawned += ")";
    UtilityFunctions::print(spawned);
}

void PoseCloneDebug::despawn() {
    if (clone_ == nullptr) return;
    clear_path();
    clone_->queue_free();
    clone_ = nullptr;
    UtilityFunctions::print(String("Pose clone removed"));
}

Transform3D PoseCloneDebug::clone_model_transform() const {
    SceneTree* tree = get_tree();
    Node* scene_root = tree != nullptr ? tree->get_current_scene() : nullptr;
    // The live model now lives under PlayerController's ModelPivot wrapper (body-yaw lag); fall
    // back to the old path just in case.
    Node3D* src_model = nullptr;
    if (scene_root != nullptr) {
        src_model = Object::cast_to<Node3D>(
            scene_root->get_node_or_null(NodePath("Player/ModelPivot/PlayerModel")));
        if (src_model == nullptr) {
            src_model =
                Object::cast_to<Node3D>(scene_root->get_node_or_null(NodePath("Player/PlayerModel")));
        }
    }
    const Vector3 origin(0.0, kModelYOffset, kModelZOffset);
    if (src_model != nullptr) {
        return Transform3D(src_model->get_global_transform().basis, origin);
    }
    const Basis basis(Vector3(-kModelScale, 0, 0), Vector3(0, kModelScale, 0),
                      Vector3(0, 0, -kModelScale));
    return Transform3D(basis, origin);
}

void PoseCloneDebug::print_pivots(Node3D* model) {
    if (model == nullptr) return;
    const Array meshes = model->find_children(String(""), String("MeshInstance3D"), true, false);
    for (int64_t i = 0; i < meshes.size(); ++i) {
        MeshInstance3D* mi = Object::cast_to<MeshInstance3D>(meshes[i]);
        if (mi == nullptr || mi->get_name() == StringName("PivotMarker")) continue;
        const Vector3 local = mi->get_position();
        const Vector3 world = mi->get_global_position();
        String line("pivot ");
        line += String(mi->get_name());
        line += " model-glb (";
        line += String::num(local.x, 1);
        line += ", ";
        line += String::num(local.y, 1);
        line += ", ";
        line += String::num(local.z, 1);
        line += ")  world (";
        line += String::num(world.x, 2);
        line += ", ";
        line += String::num(world.y, 2);
        line += ", ";
        line += String::num(world.z, 2);
        line += ")";
        UtilityFunctions::print(line);
    }
}

void PoseCloneDebug::add_pivot_markers(Node3D* model) {
    if (model == nullptr) return;
    Ref<BoxMesh> marker_mesh;
    marker_mesh.instantiate();
    marker_mesh->set_size(Vector3(1.0, 1.0, 1.0) * kPivotMarkerGlb);
    Ref<ShaderMaterial> marker_material;
    marker_material.instantiate();
    marker_material->set_shader(pivot_shader_);
    marker_material->set_shader_parameter(StringName("marker_color"), kMarkerColor);
    const Array meshes = model->find_children(String(""), String("MeshInstance3D"), true, false);
    for (int64_t i = 0; i < meshes.size(); ++i) {
        MeshInstance3D* mi = Object::cast_to<MeshInstance3D>(meshes[i]);
        if (mi == nullptr) continue;
        MeshInstance3D* marker = memnew(MeshInstance3D);
        marker->set_name(StringName("PivotMarker"));
        marker->set_mesh(marker_mesh);
        marker->set_material_override(marker_material);
        mi->add_child(marker);
    }
}
