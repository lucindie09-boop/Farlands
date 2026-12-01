// The native Viewmodel node (scripts/viewmodel.gd, deleted in the same commit): the
// bindings, `_ready`'s wiring, the frame, the swing clock and the arm's pose. The node
// tree's construction is in viewmodel_arm.cpp / viewmodel_item.cpp, the light in
// viewmodel_light.cpp and the F12 HUD in viewmodel_hud.cpp.

#include "godot_bindings/viewmodel.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/player_controller.hpp"
#include "godot_bindings/viewmodel_internal.hpp"
#include "godot_bindings/viewmodel_pose.hpp"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <utility>

using namespace godot;

using namespace viewmodel;

void Viewmodel::_bind_methods() {
    ADD_SIGNAL(MethodInfo("swung", PropertyInfo(Variant::FLOAT, "strength")));

    ClassDB::bind_method(D_METHOD("punch"), &Viewmodel::punch);
    ClassDB::bind_method(D_METHOD("place"), &Viewmodel::place);
    // The cost probe's entry point: a native `_process` is a virtual and cannot be
    // called from GDScript, so this runs the same code.
    ClassDB::bind_method(D_METHOD("step", "delta"), &Viewmodel::step);

    ClassDB::bind_method(D_METHOD("set_chunk_manager_path", "path"),
                         &Viewmodel::set_chunk_manager_path);
    ClassDB::bind_method(D_METHOD("get_chunk_manager_path"), &Viewmodel::get_chunk_manager_path);
    ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "chunk_manager_path"), "set_chunk_manager_path",
                 "get_chunk_manager_path");

    ClassDB::bind_method(D_METHOD("set_arm_index", "value"), &Viewmodel::set_arm_index);
    ClassDB::bind_method(D_METHOD("get_arm_index"), &Viewmodel::get_arm_index);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "arm_index"), "set_arm_index", "get_arm_index");
    ClassDB::bind_method(D_METHOD("set_arm_side", "value"), &Viewmodel::set_arm_side);
    ClassDB::bind_method(D_METHOD("get_arm_side"), &Viewmodel::get_arm_side);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "arm_side"), "set_arm_side", "get_arm_side");
    ClassDB::bind_method(D_METHOD("set_arm_from", "value"), &Viewmodel::set_arm_from);
    ClassDB::bind_method(D_METHOD("get_arm_from"), &Viewmodel::get_arm_from);
    ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "arm_from"), "set_arm_from", "get_arm_from");
    ClassDB::bind_method(D_METHOD("set_arm_grip", "value"), &Viewmodel::set_arm_grip);
    ClassDB::bind_method(D_METHOD("get_arm_grip"), &Viewmodel::get_arm_grip);
    ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "arm_grip"), "set_arm_grip", "get_arm_grip");
    ClassDB::bind_method(D_METHOD("set_arm_size", "value"), &Viewmodel::set_arm_size);
    ClassDB::bind_method(D_METHOD("get_arm_size"), &Viewmodel::get_arm_size);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "arm_size"), "set_arm_size", "get_arm_size");
    ClassDB::bind_method(D_METHOD("set_arm_roll", "value"), &Viewmodel::set_arm_roll);
    ClassDB::bind_method(D_METHOD("get_arm_roll"), &Viewmodel::get_arm_roll);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "arm_roll"), "set_arm_roll", "get_arm_roll");
    ClassDB::bind_method(D_METHOD("set_hold_from", "value"), &Viewmodel::set_hold_from);
    ClassDB::bind_method(D_METHOD("get_hold_from"), &Viewmodel::get_hold_from);
    ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "hold_from"), "set_hold_from", "get_hold_from");

    // Probe surface, under the script's own member names (see the class comment).
    ClassDB::bind_method(D_METHOD("_get_swing"), &Viewmodel::get_swing);
    ClassDB::bind_method(D_METHOD("_set_swing", "value"), &Viewmodel::set_swing);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_swing"), "_set_swing", "_get_swing");
    ClassDB::bind_method(D_METHOD("_get_swing_place"), &Viewmodel::get_swing_place);
    ClassDB::bind_method(D_METHOD("_set_swing_place", "value"), &Viewmodel::set_swing_place);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_swing_place"), "_set_swing_place",
                 "_get_swing_place");
    ClassDB::bind_method(D_METHOD("_get_swing_s"), &Viewmodel::get_swing_s);
    ClassDB::bind_method(D_METHOD("_set_swing_s", "value"), &Viewmodel::set_swing_s);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_swing_s"), "_set_swing_s", "_get_swing_s");
    ClassDB::bind_method(D_METHOD("_get_swing_angle"), &Viewmodel::get_swing_angle);
    ClassDB::bind_method(D_METHOD("_set_swing_angle", "value"), &Viewmodel::set_swing_angle);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_swing_angle"), "_set_swing_angle",
                 "_get_swing_angle");
    ClassDB::bind_method(D_METHOD("_get_block_id"), &Viewmodel::get_block_id);
    ClassDB::bind_method(D_METHOD("_set_block_id", "value"), &Viewmodel::set_block_id);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_block_id"), "_set_block_id", "_get_block_id");
    ClassDB::bind_method(D_METHOD("_get_display_id"), &Viewmodel::get_display_id);
    ClassDB::bind_method(D_METHOD("_set_display_id", "value"), &Viewmodel::set_display_id);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_display_id"), "_set_display_id", "_get_display_id");
    ClassDB::bind_method(D_METHOD("_get_item_poses"), &Viewmodel::get_item_poses);
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_item_poses"), "", "_get_item_poses");
    ClassDB::bind_method(D_METHOD("_get_item_pose_by_id"), &Viewmodel::get_item_pose_by_id);
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_item_pose_by_id"), "",
                 "_get_item_pose_by_id");
    ClassDB::bind_method(D_METHOD("_get_item_scale_node"), &Viewmodel::get_item_scale_node);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_item_scale_node", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "Node3D"),
                 "", "_get_item_scale_node");
    ClassDB::bind_method(D_METHOD("_get_item"), &Viewmodel::get_item);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_item", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT, "MeshInstance3D"),
                 "", "_get_item");
    ClassDB::bind_method(D_METHOD("_get_adjustment_mode"), &Viewmodel::get_adjustment_mode);
    ClassDB::bind_method(D_METHOD("_set_adjustment_mode", "value"),
                         &Viewmodel::set_adjustment_mode);
    ADD_PROPERTY(PropertyInfo(Variant::STRING, "_adjustment_mode"), "_set_adjustment_mode",
                 "_get_adjustment_mode");
    ClassDB::bind_method(D_METHOD("_item_pose_for", "id"), &Viewmodel::item_pose_for);
    ClassDB::bind_method(D_METHOD("_eye_position"), &Viewmodel::eye_position);
    ClassDB::bind_method(D_METHOD("_update_item_transform"), &Viewmodel::update_item_transform);
    ClassDB::bind_method(D_METHOD("_edit_item_pose", "keycode"), &Viewmodel::edit_item_pose);
}

void Viewmodel::set_chunk_manager_path(const NodePath& path) { chunk_manager_path_ = path; }

void Viewmodel::_ready() {
    // Absolute, as the script had it: the node hangs off the camera, and a relative
    // path would depend on which scene the body is in.
    player_ = Object::cast_to<PlayerController>(get_node_or_null(NodePath("/root/Main/Player")));
    chunk_node_ = get_node_or_null(chunk_manager_path_);
    chunks_ = Object::cast_to<VoxelEngine::ChunkManager>(chunk_node_);
    if (player_ != nullptr) {
        if (player_->has_signal("block_placed")) {
            player_->connect("block_placed", callable_mp(this, &Viewmodel::place));
        }
        // Using a crafting table (right-click opens the 3x3 menu) also swings the hand
        // like a place -- same weaker 75% endpoint stroke.
        if (player_->has_signal("crafting_table_used")) {
            player_->connect("crafting_table_used", callable_mp(this, &Viewmodel::place));
        }
        // ...but a handed ITEM that swaps itself (a rod cast/retract) plays the FULL
        // punch: a throw is the same motion as a hit.
        if (player_->has_signal("item_swapped")) {
            player_->connect("item_swapped", callable_mp(this, &Viewmodel::on_item_swapped));
        }
    }

    // ITEM2 and ITEM3 are ITEM with only their Z term lowered: one definition, so
    // re-tuning ITEM (or its peak) can never leave either stale. Built before the HUD,
    // which reads the table for its initial labels.
    Dictionary item_pose;
    item_pose["rot"] = Vector3(0.0, -692.0, 422.0);
    item_pose["pos"] = Vector3(0.0, 0.09, 0.46);
    item_pose["scale"] = 1.17;
    item_pose["peak_rot"] = Vector3(-20.0, -660.0, 372.0);
    item_pose["peak_pos"] = Vector3(-0.66, -0.03, -0.16);
    item_poses_["ITEM"] = item_pose;
    const Vector3 rot = item_pose["rot"];
    const Vector3 peak_rot = item_pose["peak_rot"];
    for (const auto& variant : {std::pair<const char*, double>{"ITEM2", kItem2ZDelta},
                                std::pair<const char*, double>{"ITEM3", kItem3ZDelta}}) {
        const double delta = variant.second;
        Dictionary derived;
        derived["rot"] = rot + Vector3(0.0, 0.0, delta);
        derived["pos"] = item_pose["pos"];
        derived["scale"] = item_pose["scale"];
        derived["peak_rot"] = peak_rot + Vector3(0.0, 0.0, delta);
        derived["peak_pos"] = item_pose["peak_pos"];
        item_poses_[variant.first] = derived;
    }

    load_block_definitions();
    load_block_shapes();
    load_item_poses();

    // Shared container that gets the swing bob and equip nudge.
    hand_bob_ = memnew(Node3D);
    add_child(hand_bob_);
    build_arm();
    build_item();
    create_hud();
}

void Viewmodel::_process(double delta) {
    if (player_ == nullptr) {
        return;
    }
    set_visible(!player_->get_third_person() && !player_->is_dead());
    // Pushed before the visibility test, so returning to first person never shows a
    // frame of last-hour lighting on the arm or the item.
    push_world_lighting(delta);
    // The swing's clock runs whether or not this hand is drawn: the third-person body
    // plays the same stroke, and the break loop's repeats have to keep arriving while
    // the first-person hand is hidden.
    tick_swing(delta);
    if (!is_visible()) {
        return;
    }
    if (freeze_animations_) {
        // Reconfiguration mode: pin every animation at rest and just apply the tuned
        // pose, so the F12 HUD adjustments show up without motion noise.
        swing_ = 0.0;
        swing_place_ = 0.0;
        swing_strength_ = kSwingPunch;
        equip_ = 1.0;
        is_swapping_ = false;
        item_sway_offset_ = Vector3();
        mouse_delta_ = Vector2();
        bob_ = 0.0;
        bob_offset_ = Vector3();
        bob_rotation_ = Vector3();
        has_last_pos_ = false;
        if (hand_bob_ != nullptr) {
            hand_bob_->set_rotation(Vector3());
        }
        if (arm_ != nullptr) {
            arm_->set_visible(block_id_ <= 0);
        }
        update_swing_hooks();
        refresh_held_item();
        return;
    }
    // The active swing is whichever timer is further along; the place stroke reaches a
    // weaker endpoint than a full punch.
    if (swing_place_ > swing_) {
        swing_strength_ = kSwingPlace;
    } else {
        swing_strength_ = kSwingPunch;
    }

    // Equip animation: both normal equip and swap take 0.25s.
    equip_ = Math::move_toward(equip_, 1.0, delta / 0.25);

    if (arm_ != nullptr) {
        int32_t active_display_id = block_id_;
        if (is_swapping_) {
            active_display_id = equip_ < 0.5 ? prev_block_id_ : block_id_;
        }
        arm_->set_visible(active_display_id <= 0);
    }

    // Scaled Minecraft-style viewmodel lag; the sway maths lives in ViewmodelPose.
    item_sway_offset_ = ViewmodelPose::step_sway(delta, mouse_delta_, item_sway_offset_);
    mouse_delta_ = Vector2();
    if (hand_bob_ != nullptr) {
        hand_bob_->set_rotation(item_sway_offset_ + bob_rotation_ * (Math_PI / 180.0));
    }

    const Vector3 p = player_->get_global_position();
    const Dictionary bob_data =
        ViewmodelPose::step_walk_bob(delta, p, last_pos_, has_last_pos_,
                                     player_->is_on_floor(), walk_dist_, bob_);
    walk_dist_ = bob_data["walk_dist"];
    bob_ = bob_data["bob"];
    bob_offset_ = bob_data["bob_offset"];
    bob_rotation_ = bob_data["bob_rotation"];
    last_pos_ = bob_data["last_pos"];
    has_last_pos_ = bob_data["has_last_pos"];

    update_swing_hooks();
    refresh_held_item();
}

void Viewmodel::punch() {
    swing_ = 1.0;
    emit_signal("swung", kSwingPunch);
}

void Viewmodel::place() {
    swing_place_ = 1.0;
    emit_signal("swung", kSwingPlace);
}

void Viewmodel::on_item_swapped(int64_t slot) {
    instant_swap_slot_ = static_cast<int32_t>(slot);
    punch();
}

void Viewmodel::tick_swing(double delta) {
    if (swing_ > 0.0) {
        swing_ = std::max(swing_ - delta / kSwingSeconds, 0.0);
    }
    if (swing_ <= 0.0 && is_breaking()) {
        swing_ = 1.0;
        emit_signal("swung", kSwingPunch);
    }
    if (swing_place_ > 0.0) {
        swing_place_ = std::max(swing_place_ - delta / kSwingSeconds, 0.0);
    }
}

bool Viewmodel::is_breaking() const {
    if (player_ == nullptr) {
        return false;
    }
    const Dictionary state = player_->get_break_state();
    return state.get("active", false);
}

void Viewmodel::update_swing_hooks() {
    // The active swing is the closer-to-rest (larger) punch/place timer, so a quick
    // place right after a punch doesn't discard the punch's remaining motion.
    const Dictionary pose = ViewmodelPose::compute_swing_pose(
        swing_, swing_place_, swing_strength_, equip_, is_swapping_, rotation_x_, rotation_y_,
        rotation_z_, arm_position_x_, arm_position_y_, arm_position_z_, bob_offset_, peak_rot(),
        peak_pos());
    if (hand_bob_ != nullptr) {
        hand_bob_->set_position(pose["hand_bob_pos"]);
    }
    update_arm_animation(pose["arm_rot"], pose["arm_pos"]);
    swing_s_ = pose["swing_s"];
    swing_angle_ = pose["swing_angle"];
    // The item swing is applied inside the item transform; leave the pivot at its
    // resting shoulder so it does not stack.
    if (swing_node_ != nullptr) {
        swing_node_->set_position(pose["swing_node_pos"]);
        swing_node_->set_rotation_degrees(Vector3());
    }
}

void Viewmodel::update_arm_animation(const Vector3& current_rot, const Vector3& current_pos) {
    if (arm_pivot_ == nullptr) {
        return;
    }
    // Vanilla arm basis + the interpolated HUD rotation values.
    Basis basis = mc_arm_basis().rotated(Vector3(1, 0, 0), Math::deg_to_rad(-current_rot.x));
    basis = basis.rotated(Vector3(0, 1, 0), Math::deg_to_rad(current_rot.y));
    basis = basis.rotated(Vector3(0, 0, 1), Math::deg_to_rad(current_rot.z));
    arm_pivot_->set_basis(basis);
    if (arm_root_ != nullptr) {
        arm_root_->set_position(current_pos);
    }
}

void Viewmodel::update_arm_rotation() {
    if (arm_pivot_ != nullptr) {
        // The source pose is the exact MC_ARM_BASIS matrix (avoids Godot's Euler-order
        // ambiguity). The F12 HUD rotation keys apply a small euler delta on top.
        Basis basis = mc_arm_basis().rotated(Vector3(1, 0, 0), Math::deg_to_rad(-rotation_x_));
        basis = basis.rotated(Vector3(0, 1, 0), Math::deg_to_rad(rotation_y_));
        basis = basis.rotated(Vector3(0, 0, 1), Math::deg_to_rad(rotation_z_));
        arm_pivot_->set_basis(basis);
    }
    if (arm_ != nullptr) {
        arm_->set_position(Vector3(0, -12.0, 0) * kModelScale);
        // The arm node (a glb MeshInstance3D) scales itself: its origin is the shoulder
        // pivot, so scaling grows the arm from the joint.
        arm_->set_scale(Vector3(1, 1, 1) * kModelScale * arm_scale_);
    }
    if (arm_root_ != nullptr) {
        arm_root_->set_position(Vector3(arm_position_x_, arm_position_y_, arm_position_z_));
    }
}

String Viewmodel::item_pose_for(int64_t id) const {
    return item_pose_by_id_.get(static_cast<int32_t>(id), "ITEM");
}
