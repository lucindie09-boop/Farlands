// The native third-person body. This file is the surface: the frame's order, the
// goblin's hook dispatch and head look. The bindings are player_model_bindings.cpp;
// the rig, clips, pose tables, hands and skin are their own files beside it.

#include "godot_bindings/player_model.hpp"

#include "godot_bindings/player_model_internal.hpp"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/core/object.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

Ref<Shader> load_shader(const char* path) {
    return Ref<Shader>(Object::cast_to<Shader>(ResourceLoader::get_singleton()->load(path).ptr()));
}

Ref<Script> load_script(const char* path) {
    return Ref<Script>(Object::cast_to<Script>(ResourceLoader::get_singleton()->load(path).ptr()));
}

Ref<Animation> load_animation(const char* path) {
    return Ref<Animation>(Object::cast_to<Animation>(ResourceLoader::get_singleton()->load(path).ptr()));
}

}  // namespace

PlayerModel::PlayerModel() {
    skin_texture_ = Ref<Texture2D>(Object::cast_to<Texture2D>(
        ResourceLoader::get_singleton()->load("res://assets/textures/skin.png").ptr()));
    body_shader_ = load_shader("res://assets/shaders/body_shader.gdshader");
    item_shader_ = load_shader("res://assets/shaders/item_shader.gdshader");
    uv_overlay_shader_ = load_shader("res://assets/shaders/skin_uv_overlay.gdshader");
    clip_idle_ = load_animation("res://assets/animations/Idle.anim");
    clip_run_ = load_animation("res://assets/animations/Run.anim");
    clip_retarget_script_ = load_script("res://scripts/clip_retarget.gd");
    item_poses_script_ = load_script("res://scripts/item_poses.gd");
    restart_swing_ = Quaternion();
    restart_chest_ = Quaternion();
    restart_other_ = Quaternion();
}

PlayerModel::~PlayerModel() {
    // The tear-down, not the reparent: PlayerController moves a live body under
    // ModelPivot, and that exit must not forget a material the body still uses.
    if (body_material_.is_valid()) {
        PlayerModelDetail::forget_material(body_material_->get_instance_id());
    }
}

void PlayerModel::_ready() { native_ready(); }

void PlayerModel::native_ready() {
    if (ready_done_) {
        return;
    }
    if (owner_ == nullptr) {
        owner_ = this;
    }
    ready_done_ = true;
    make_body_meshes();
    init_world_lighting();
    apply_skin_texture();
    init_chest_pivot();
    init_held_arm();
    init_other_arm();
    init_body_animation();
    head_ = owner_ != nullptr ? Object::cast_to<Node3D>(owner_->find_child("head", true, false))
                              : nullptr;
    init_held_item();
    connect_swing();
}

void PlayerModel::_process(double delta) { native_process(delta); }

void PlayerModel::native_process(double delta) {
    const int64_t frame = Engine::get_singleton()->get_process_frames();
    if (frame == last_process_frame_) {
        return;
    }
    last_process_frame_ = frame;
    scripted_frame_ = skip_head_look_ || inspect_pose_ || inspect_share_ > 0.0 ||
                      hand_swing_ > 0.0;
    apply_hand_swing(delta);
    push_world_lighting(delta);
    native_posed_ = native_frame_;
    update_held_item();
    update_offhand_light();
    update_main_hand_light();
    if (skip_head_look_) {
        if (tree_ != nullptr && tree_->is_active()) {
            tree_->set_active(false);
        }
        apply_rest_pose();
        clip_ = String();
        return;
    }
    if (inspect_pose_ || inspect_share_ > 0.0) {
        animate_body(delta);
        hold_inspect_pose(delta);
        track_head_look();
        return;
    }
    animate_body(delta);
    track_head_look();
}

void PlayerModel::_exit_tree() { native_exit_tree(); }

void PlayerModel::native_exit_tree() {
    // Reparenting also exits the tree. Only a node actually on its way out owns
    // a material that must leave the shared feed cache; the destructor catches
    // the free() path, where queue_free has not marked the node.
    if (!is_queued_for_deletion() || exit_done_) {
        return;
    }
    exit_done_ = true;
    if (body_material_.is_valid()) {
        PlayerModelDetail::forget_material(body_material_->get_instance_id());
    }
}

bool PlayerModel::script_has(const StringName& method) const {
    const Ref<Script> script = owner_ != nullptr ? owner_->get_script() : get_script();
    if (script != hook_script_) {
        hook_script_ = script;
        hook_cache_.clear();
    }
    if (!script.is_valid()) {
        return false;
    }
    // Script::has_method is Object's method on the RESOURCE, not the methods the script
    // defines; the script-method list is the one that answers this question. The list is
    // scanned once per script per hook, because the frame asks several of these questions
    // every frame and a method-list allocation per question is measurable.
    const std::string key(String(method).utf8().get_data());
    const auto found = hook_cache_.find(key);
    if (found != hook_cache_.end()) {
        return found->second;
    }
    const TypedArray<Dictionary> methods = script->get_script_method_list();
    bool present = false;
    for (int64_t i = 0; i < methods.size(); ++i) {
        const Dictionary& entry = methods[i];
        if (String(entry.get("name", String())) == String(method)) {
            present = true;
            break;
        }
    }
    hook_cache_[key] = present;
    return present;
}

Variant PlayerModel::call_script(const StringName& method, const Variant& arg) {
    if (owner_ == nullptr) {
        return Variant();
    }
    if (arg.get_type() == Variant::NIL) {
        return owner_->call(method);
    }
    return owner_->call(method, arg);
}

String PlayerModel::script_string(const StringName& method, const String& fallback) const {
    if (!script_has(method)) {
        return fallback;
    }
    const Variant value = const_cast<PlayerModel*>(this)->call_script(method);
    return value.get_type() == Variant::STRING ? String(value) : fallback;
}

double PlayerModel::script_double(const StringName& method, double fallback) const {
    if (!script_has(method)) {
        return fallback;
    }
    const Variant value = const_cast<PlayerModel*>(this)->call_script(method);
    return value.get_type() == Variant::NIL ? fallback : static_cast<double>(value);
}

bool PlayerModel::script_bool(const StringName& method, bool fallback) const {
    if (!script_has(method)) {
        return fallback;
    }
    const Variant value = const_cast<PlayerModel*>(this)->call_script(method);
    return value.get_type() == Variant::NIL ? fallback : static_cast<bool>(value);
}

String PlayerModel::held_arm_name() const { return script_string("_held_arm_name", "arm"); }

String PlayerModel::inspect_arm() const { return script_string("_inspect_arm", "arm"); }

double PlayerModel::inspect_sign() const { return script_double("_inspect_sign", -1.0); }

bool PlayerModel::arms_are_batched() const {
    return script_bool("_arms_are_batched", false);
}

void PlayerModel::push_batch_hands() {
    if (script_has("_push_batch_hands")) {
        const Variant ignored = call_script("_push_batch_hands");
        (void)ignored;
    }
}

void PlayerModel::feed_hands() {
    if (body_material_.is_valid()) {
        feed_material(body_material_);
    }
    for (const Dictionary* hand : {&offhand_, &main_hand_item_}) {
        if (hand->is_empty()) {
            continue;
        }
        const Ref<ShaderMaterial> material = hand->get("material", Variant());
        if (!material.is_valid()) {
            continue;
        }
        hand_feed_timer_ = 0.0;
        feed_hand_material(material);
    }
}

Node* PlayerModel::look_controller() {
    if (look_controller_resolved_) {
        return look_controller_cache_;
    }
    look_controller_cache_ = resolve_look_controller();
    look_controller_resolved_ = true;
    return look_controller_cache_;
}

Node* PlayerModel::resolve_look_controller() {
    Node* node = owner_;
    while (node != nullptr) {
        if (node->has_method("get_aim_direction")) {
            return node;
        }
        node = node->get_parent();
    }
    SceneTree* const scene_tree = owner_ != nullptr ? owner_->get_tree() : nullptr;
    if (scene_tree == nullptr) {
        return nullptr;
    }
    Node* const scene = scene_tree->get_current_scene();
    if (scene == nullptr) {
        return nullptr;
    }
    Node* const player = scene->get_node_or_null("Player");
    if (player != nullptr && player->has_method("get_aim_direction")) {
        return player;
    }
    return nullptr;
}

double PlayerModel::aim_pitch() {
    Node* const ctrl = look_controller();
    Node3D* const ctrl_3d = Object::cast_to<Node3D>(ctrl);
    if (ctrl_3d == nullptr) {
        return 0.0;
    }
    const Quaternion ctrl_q = ctrl_3d->get_global_transform().basis.get_rotation_quaternion();
    const Vector3 direction = ctrl->call("get_aim_direction");
    const Vector3 local = ctrl_q.inverse().xform(direction).normalized();
    return -std::asin(std::clamp(static_cast<double>(local.y), -1.0, 1.0));
}

void PlayerModel::track_head_look() {
    if (script_has("_track_head_look")) {
        const Variant ignored = call_script("_track_head_look");
        (void)ignored;
        return;
    }
    track_head_look_internal();
}

void PlayerModel::track_head_look_internal() {
    if (head_ == nullptr || head_->get_parent() == nullptr) {
        return;
    }
    const Quaternion parent_q =
        Object::cast_to<Node3D>(head_->get_parent())
            ->get_global_transform()
            .basis.get_rotation_quaternion();
    if (Node* const ctrl = look_controller(); ctrl != nullptr) {
        Node3D* const ctrl_3d = Object::cast_to<Node3D>(ctrl);
        if (ctrl_3d == nullptr) {
            return;
        }
        const Quaternion ctrl_q = ctrl_3d->get_global_transform().basis.get_rotation_quaternion();
        const double pitch = -aim_pitch();
        const Quaternion look_q = ctrl_q * Quaternion(Vector3(1, 0, 0), pitch);
        head_->set_quaternion(parent_q.inverse() * look_q * Quaternion(Vector3(0, 1, 0), Math_PI));
        return;
    }
    Viewport* const viewport = owner_ != nullptr ? owner_->get_viewport() : nullptr;
    Camera3D* const camera = viewport != nullptr ? viewport->get_camera_3d() : nullptr;
    if (camera == nullptr) {
        return;
    }
    const Quaternion camera_q =
        camera->get_global_transform().basis.get_rotation_quaternion();
    head_->set_quaternion(parent_q.inverse() * camera_q * Quaternion(Vector3(0, 1, 0), Math_PI));
}
