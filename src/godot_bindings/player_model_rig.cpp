// The rig half of the native PlayerModel: the body's material and meshes, the chest and
// shoulder pivots, and the swing hook. The clips and their blend tree are
// player_model_clips.cpp.

#include "godot_bindings/player_model.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/player_model_internal.hpp"

#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/callable.hpp>

using namespace godot;

namespace {

const char* const kBodyParts[] = {"arm", "arm2", "leg", "leg2", "torso", "head"};

String other_arm_name(const PlayerModel& body) {
    return body.held_arm_name() == "arm" ? "arm2" : "arm";
}

}  // namespace

Array PlayerModel::rig_parts() const {
    Array parts;
    for (const char* part : kBodyParts) {
        Node* const node = owner_ != nullptr ? owner_->find_child(part, true, false) : nullptr;
        MeshInstance3D* const mesh = Object::cast_to<MeshInstance3D>(node);
        if (mesh != nullptr) {
            parts.push_back(mesh);
        }
    }
    return parts;
}

void PlayerModel::apply_rest_pose() {
    const Array parts = rig_parts();
    for (int64_t i = 0; i < parts.size(); ++i) {
        MeshInstance3D* const mesh = Object::cast_to<MeshInstance3D>(parts[i]);
        if (mesh != nullptr) {
            mesh->set_quaternion(PlayerModelDetail::rest_of(
                clip_rest_, String(mesh->get_name()), mesh->get_quaternion()));
        }
    }
}

void PlayerModel::capture_clip_base() {
    clip_rest_.clear();
    for (const char* part : kBodyParts) {
        Node3D* const node = owner_ != nullptr
                                 ? Object::cast_to<Node3D>(owner_->find_child(part, true, false))
                                 : nullptr;
        if (node != nullptr) {
            clip_rest_[part] = node->get_quaternion();
        }
    }
}

String PlayerModel::part_path(const String& part) const {
    Node* const node = owner_ != nullptr ? owner_->find_child(part, true, false) : nullptr;
    return node != nullptr ? String(owner_->get_path_to(node)) : part;
}

String PlayerModel::part_of_path(const String& path) const {
    const Node* const node = owner_ != nullptr ? owner_->get_node_or_null(NodePath(path)) : nullptr;
    return node != nullptr ? String(node->get_name()) : path;
}

Dictionary PlayerModel::rest_by_path() const {
    Dictionary by_path;
    const Array keys = clip_rest_.keys();
    for (int64_t i = 0; i < keys.size(); ++i) {
        const String part = keys[i];
        by_path[part_path(part)] = clip_rest_[part];
    }
    return by_path;
}

void PlayerModel::make_body_meshes() {
    body_meshes_.clear();
    const Array children = owner_ != nullptr
                               ? owner_->find_children("", "MeshInstance3D", true, false)
                               : Array();
    for (int64_t i = 0; i < children.size(); ++i) {
        MeshInstance3D* const mesh = Object::cast_to<MeshInstance3D>(children[i]);
        if (mesh != nullptr && mesh->get_mesh().is_valid()) {
            body_meshes_.push_back(as_variant(mesh));
        }
    }
}

Node* PlayerModel::world_chunk_manager() const {
    // An editor preview is not in the active scene tree, where an absolute path is not a
    // legal query and would log an error before the scene is run.
    Node* const direct = owner_ != nullptr && owner_->is_inside_tree()
                             ? owner_->get_node_or_null("/root/Main/ChunkManager")
                             : nullptr;
    if (direct != nullptr) {
        return direct;
    }
    const SceneTree* const scene_tree = owner_ != nullptr ? owner_->get_tree() : nullptr;
    if (scene_tree == nullptr) {
        return nullptr;
    }
    Node* const scene = scene_tree->get_current_scene();
    return scene != nullptr ? scene->get_node_or_null("ChunkManager") : nullptr;
}

double PlayerModel::body_centre_height() const {
    AABB total;
    bool any = false;
    for (int64_t i = 0; i < body_meshes_.size(); ++i) {
        MeshInstance3D* const mesh = Object::cast_to<MeshInstance3D>(body_meshes_[i]);
        if (mesh == nullptr || mesh->get_mesh().is_null()) {
            continue;
        }
        const AABB box = mesh->get_transform().xform(mesh->get_mesh()->get_aabb());
        total = any ? total.merge(box) : box;
        any = true;
    }
    return any ? total.get_center().y : 0.0;
}

void PlayerModel::init_world_lighting() {
    if (owner_ != nullptr && Object::cast_to<SubViewport>(owner_->get_viewport()) != nullptr) {
        return;
    }
    chunk_manager_ = world_chunk_manager();
    if (chunk_manager_ == nullptr) {
        return;
    }
    make_body_meshes();
    if (body_meshes_.is_empty()) {
        chunk_manager_ = nullptr;
        return;
    }
    if (script_has("_make_body_material")) {
        const Variant material = call_script("_make_body_material");
        if (material.get_type() == Variant::OBJECT) {
            body_material_ = material;
        }
    }
    if (body_material_.is_null()) {
        body_material_ = make_body_material();
    }
    for (int64_t i = 0; i < body_meshes_.size(); ++i) {
        MeshInstance3D* const mesh = Object::cast_to<MeshInstance3D>(body_meshes_[i]);
        if (mesh == nullptr || mesh->get_mesh().is_null()) {
            continue;
        }
        const int32_t surfaces = mesh->get_mesh()->get_surface_count();
        for (int32_t surface = 0; surface < surfaces; ++surface) {
            mesh->set_surface_override_material(surface, body_material_);
        }
    }
    body_height_ = body_centre_height();
}

void PlayerModel::init_chest_pivot() {
    Node3D* const torso = Object::cast_to<Node3D>(owner_->find_child("torso", true, false));
    if (torso == nullptr || torso->get_parent() == nullptr) {
        return;
    }
    Node3D* const pivot = memnew(Node3D);
    pivot->set_name("ChestTwist");
    torso->get_parent()->add_child(pivot);
    pivot->set_global_position(torso->get_global_position());
    const String parts[] = {"torso", held_arm_name(), other_arm_name(*this)};
    for (const String& part : parts) {
        Node3D* const node = owner_ != nullptr
                                 ? Object::cast_to<Node3D>(owner_->find_child(part, true, false))
                                 : nullptr;
        if (node != nullptr && node != pivot) {
            node->reparent(pivot, true);
        }
    }
    chest_pivot_ = pivot;
}

void PlayerModel::init_held_arm() {
    MeshInstance3D* const arm = Object::cast_to<MeshInstance3D>(
        owner_->find_child(held_arm_name(), true, false));
    if (arm == nullptr || arm->get_parent() == nullptr) {
        return;
    }
    held_arm_ = arm;
    Node3D* const pivot = memnew(Node3D);
    pivot->set_name("HeldArmPivot");
    held_pivot_ = pivot;
    Node* const parent = arm->get_parent();
    parent->add_child(pivot);
    pivot->set_position(arm->get_position());
    Node3D* const swing = memnew(Node3D);
    swing->set_name("SwingPivot");
    pivot->add_child(swing);
    swing_pivot_ = swing;
    arm->reparent(swing, false);
    arm->set_position(Vector3());
}

void PlayerModel::init_other_arm() {
    MeshInstance3D* const arm = Object::cast_to<MeshInstance3D>(
        owner_->find_child(other_arm_name(*this), true, false));
    if (arm == nullptr || arm->get_parent() == nullptr) {
        return;
    }
    Node3D* const pivot = memnew(Node3D);
    pivot->set_name("OffArmPivot");
    other_pivot_ = pivot;
    Node* const parent = arm->get_parent();
    parent->add_child(pivot);
    pivot->set_position(arm->get_position());
    arm->reparent(pivot, false);
    arm->set_position(Vector3());
}

void PlayerModel::connect_swing() {
    if (held_controller_ == nullptr) {
        return;
    }
    Node* const hand = held_controller_->get_node_or_null("Camera3D/Viewmodel");
    if (hand == nullptr || !hand->has_signal("swung")) {
        return;
    }
    const Callable callback(this, "_on_swung");
    if (!hand->is_connected("swung", callback)) {
        hand->connect("swung", callback);
    }
}
