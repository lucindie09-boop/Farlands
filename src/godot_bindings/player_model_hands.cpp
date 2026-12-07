// The hands: the player's hotbar-fed main hand, the mob's offhand and main hand, the
// measured grip in `_seat`, and the third-person strike.

#include "godot_bindings/player_model.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/block_textures.hpp"
#include "godot_bindings/player_model_internal.hpp"
#include "godot_bindings/viewmodel_meshes.hpp"

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

void PlayerModel::init_held_item() {
    if (body_material_.is_null()) {
        return;
    }
    Node* controller = owner_;
    while (controller != nullptr && !controller->has_method("get_aim_direction")) {
        controller = controller->get_parent();
    }
    if (controller == nullptr) {
        return;
    }
    if (held_arm_ == nullptr || held_arm_->get_mesh().is_null()) {
        return;
    }
    held_controller_ = controller;
    held_arm_box_ = held_arm_->get_mesh()->get_aabb();
    held_material_.instantiate();
    held_material_->set_shader(item_shader_);
    held_item_ = memnew(MeshInstance3D);
    held_item_->set_name("HeldItem");
    held_item_->set_material_override(held_material_);
    held_item_->set_visible(false);
    held_arm_->add_child(held_item_);
}

void PlayerModel::update_held_item() {
    if (held_item_ == nullptr || held_controller_ == nullptr) {
        return;
    }
    const int64_t slot = held_controller_->call("get_selected_hotbar_slot");
    const int64_t id = held_controller_->call("get_hotbar_slot_block_id", slot);
    if (id != held_id_) {
        held_id_ = id;
        hold(held_item_, id);
    }
    if (!held_item_->is_visible()) {
        return;
    }
    const Ref<Texture2D> tex = BlockTextures::get_texture(static_cast<int32_t>(held_id_));
    if (tex.is_valid()) {
        held_material_->set_shader_parameter("albedo_texture", tex);
    }
    if (chunk_manager_ != nullptr) {
        chunk_manager_->call("apply_item_lighting", held_material_);
    }
    held_item_->set_instance_shader_parameter("item_light", body_light_);
}

bool PlayerModel::hold(MeshInstance3D* item, int64_t id) {
    if (item == nullptr) {
        return false;
    }
    if (!seat(main_hand(), id)) {
        pose_held_arm(false);
        return false;
    }
    pose_held_arm(true);
    return true;
}

Dictionary PlayerModel::main_hand() const {
    Dictionary slot;
    slot["arm"] = held_arm_;
    slot["box"] = held_arm_box_;
    slot["item"] = held_item_;
    slot["material"] = held_material_;
    slot["facing"] = 1.0;
    return slot;
}

bool PlayerModel::seat(const Dictionary& slot, int64_t id) {
    if (!slot.has("item") || !slot.has("material") || !slot.has("box") ||
        !slot.has("facing")) {
        return false;
    }
    MeshInstance3D* const item = Object::cast_to<MeshInstance3D>(slot.get("item", Variant()));
    const Ref<ShaderMaterial> material = slot.get("material", Variant());
    const AABB arm_box = slot.get("box", AABB());
    const double facing = slot.get("facing", 1.0);
    if (item == nullptr || material.is_null()) {
        return false;
    }
    if (id <= 0) {
        item->set_visible(false);
        return false;
    }
    const Ref<Texture2D> tex = BlockTextures::get_texture(static_cast<int32_t>(id));
    if (tex.is_null()) {
        item->set_visible(false);
        return false;
    }
    const bool is_sprite = BlockTextures::is_item(static_cast<int32_t>(id));
    String pose;
    if (is_sprite && item_poses_script_.is_valid()) {
        const Variant value = item_poses_script_->call("pose_for", id);
        if (value.get_type() == Variant::STRING) {
            pose = value;
        }
    }
    const bool is_item2 = pose == "ITEM2";
    const Ref<ArrayMesh> mesh = held_mesh_of(id, tex);
    if (mesh.is_null()) {
        item->set_visible(false);
        return false;
    }
    item->set_mesh(mesh);
    item->set_visible(true);
    double size_fraction = PlayerModelDetail::kHeldBlockArmLengths;
    if (is_sprite) {
        size_fraction = is_item2 ? PlayerModelDetail::kHeldItem2ArmLengths
                                 : PlayerModelDetail::kHeldItemArmLengths;
    }
    const double size = arm_box.size.y * size_fraction;
    item->set_scale(Vector3(1, 1, 1) * size);
    Vector3 turn = Vector3(0.0, 45.0, 0.0);
    if (is_sprite) {
        turn = is_item2 ? Vector3(90.0, 0.0, 0.0) : Vector3(180.0, 90.0, 135.0);
    }
    if (facing < 0.0) {
        turn = Vector3(turn.x, turn.y + PlayerModelDetail::kHeldMirrorYaw, turn.z);
    }
    item->set_rotation_degrees(turn);
    const Transform3D turned(Basis::from_euler(turn * (Math_PI / 180.0)), Vector3());
    const AABB placed = turned.xform(mesh->get_aabb());
    const double reach = is_sprite ? mesh->get_aabb().size.z : placed.size.z;
    double forward = reach * size * 0.5;
    if (is_sprite) {
        forward += arm_box.size.y *
                   (is_item2 ? PlayerModelDetail::kHeldItem2Forward
                             : PlayerModelDetail::kHeldSpriteForward);
    } else {
        forward -= arm_box.size.y * PlayerModelDetail::kHeldBlockBack;
    }
    const Vector3 centre = placed.get_center();
    double rise = 0.0;
    if (is_sprite) {
        rise = arm_box.size.y * PlayerModelDetail::kHeldSpriteRise;
    } else {
        rise = mesh->get_aabb().size.y * size * PlayerModelDetail::kHeldBlockRise;
    }
    const double seat_z = facing >= 0.0 ? arm_box.position.z + arm_box.size.z + forward
                                       : arm_box.position.z - forward;
    item->set_position(Vector3(arm_box.get_center().x - centre.x * size,
                              arm_box.position.y + rise, seat_z));
    material->set_shader_parameter("albedo_texture", tex);
    material->set_shader_parameter("alpha_scissor", is_sprite ? 0.5 : 0.0);
    return true;
}

void PlayerModel::hold_offhand(const String& arm_name, int64_t id, double facing) {
    if (body_material_.is_null()) {
        return;
    }
    if (id <= 0 && offhand_.is_empty()) {
        return;
    }
    MeshInstance3D* const arm = Object::cast_to<MeshInstance3D>(
        owner_->find_child(arm_name, true, false));
    if (arm == nullptr || arm->get_mesh().is_null()) {
        return;
    }
    if (offhand_.is_empty() || Object::cast_to<Node>(offhand_.get("arm", Variant())) != arm) {
        init_offhand(arm);
    }
    offhand_["facing"] = facing;
    seat(offhand_, id);
    push_batch_hands();
}

void PlayerModel::init_offhand(MeshInstance3D* arm) {
    Ref<ShaderMaterial> material;
    material.instantiate();
    material->set_shader(item_shader_);
    MeshInstance3D* const item = memnew(MeshInstance3D);
    item->set_name("OffhandItem");
    item->set_material_override(material);
    item->set_visible(false);
    hand_parent(arm)->add_child(item);
    Dictionary slot;
    slot["arm"] = as_variant(arm);
    slot["box"] = arm->get_mesh()->get_aabb();
    slot["item"] = as_variant(item);
    slot["material"] = material;
    slot["facing"] = 1.0;
    offhand_ = slot;
}

void PlayerModel::hold_main(const String& arm_name, int64_t id, double facing) {
    if (body_material_.is_null()) {
        return;
    }
    if (id <= 0 && main_hand_item_.is_empty()) {
        return;
    }
    MeshInstance3D* const arm = Object::cast_to<MeshInstance3D>(
        owner_->find_child(arm_name, true, false));
    if (arm == nullptr || arm->get_mesh().is_null()) {
        return;
    }
    if (main_hand_item_.is_empty() ||
        Object::cast_to<Node>(main_hand_item_.get("arm", Variant())) != arm) {
        init_main_hand(arm);
    }
    main_hand_item_["facing"] = facing;
    pose_held_arm(seat(main_hand_item_, id));
    push_batch_hands();
}

void PlayerModel::init_main_hand(MeshInstance3D* arm) {
    Ref<ShaderMaterial> material;
    material.instantiate();
    material->set_shader(item_shader_);
    MeshInstance3D* const item = memnew(MeshInstance3D);
    item->set_name("MainHandItem");
    item->set_material_override(material);
    item->set_visible(false);
    hand_parent(arm)->add_child(item);
    Dictionary slot;
    slot["arm"] = as_variant(arm);
    slot["box"] = arm->get_mesh()->get_aabb();
    slot["item"] = as_variant(item);
    slot["material"] = material;
    slot["facing"] = 1.0;
    main_hand_item_ = slot;
}

bool PlayerModel::main_hand_filled() const {
    if (held_item_ != nullptr && held_item_->is_visible()) {
        return true;
    }
    MeshInstance3D* const item = Object::cast_to<MeshInstance3D>(
        main_hand_item_.get("item", Variant()));
    return item != nullptr && item->is_visible();
}

Node3D* PlayerModel::hand_parent(MeshInstance3D* arm) const { return arm; }

Vector3 PlayerModel::get_offhand_global_position() const {
    if (offhand_.is_empty()) {
        return owner_ != nullptr ? owner_->get_global_position() : Vector3();
    }
    MeshInstance3D* const item = Object::cast_to<MeshInstance3D>(
        offhand_.get("item", Variant()));
    if (item == nullptr || !item->is_visible()) {
        return owner_ != nullptr ? owner_->get_global_position() : Vector3();
    }
    return item->get_global_position();
}

Vector3 PlayerModel::get_main_hand_global_position() const {
    if (main_hand_item_.is_empty()) {
        return owner_ != nullptr ? owner_->get_global_position() : Vector3();
    }
    MeshInstance3D* const item = Object::cast_to<MeshInstance3D>(
        main_hand_item_.get("item", Variant()));
    if (item == nullptr || !item->is_visible()) {
        return owner_ != nullptr ? owner_->get_global_position() : Vector3();
    }
    return item->get_global_position();
}

void PlayerModel::update_offhand_light() {
    if (offhand_.is_empty() || chunk_manager_ == nullptr) {
        return;
    }
    MeshInstance3D* const item = Object::cast_to<MeshInstance3D>(
        offhand_.get("item", Variant()));
    const Ref<ShaderMaterial> material = offhand_.get("material", Variant());
    if (item == nullptr || material.is_null() || !item->is_visible()) {
        return;
    }
    feed_hand_material(material);
    item->set_instance_shader_parameter("item_light", body_light_);
}

void PlayerModel::update_main_hand_light() {
    if (main_hand_item_.is_empty() || chunk_manager_ == nullptr) {
        return;
    }
    MeshInstance3D* const item = Object::cast_to<MeshInstance3D>(
        main_hand_item_.get("item", Variant()));
    const Ref<ShaderMaterial> material = main_hand_item_.get("material", Variant());
    if (item == nullptr || material.is_null() || !item->is_visible()) {
        return;
    }
    feed_hand_material(material);
    item->set_instance_shader_parameter("item_light", body_light_);
}

void PlayerModel::feed_hand_material(const Ref<ShaderMaterial>& material) {
    if (material.is_null() || chunk_manager_ == nullptr) {
        return;
    }
    if (arms_are_batched()) {
        if (hand_feed_timer_ > 0.0) {
            return;
        }
        hand_feed_timer_ = PlayerModelDetail::kHandFeedSeconds;
    }
    chunk_manager_->call("apply_item_lighting", material);
}

void PlayerModel::set_inspect_pose(bool on, double pitch) {
    if (on && pitch > 0.0) {
        inspect_pitch_ = pitch;
    }
    inspect_pose_ = on;
    if (on) {
        scripted_frame_ = true;
    }
}

void PlayerModel::pose_held_arm(bool held) {
    if (held_pivot_ == nullptr) {
        return;
    }
    held_pivot_->set_rotation_degrees(
        Vector3(held ? PlayerModelDetail::kHeldArmPitch * inspect_sign() : 0.0, 0.0, 0.0));
    set_held_swing(held);
}

void PlayerModel::set_held_swing(bool held) {
    const String arm_name = held_arm_name();
    if (run_clip_.is_null() || held == held_swing_half_ || !clip_rest_.has(arm_name)) {
        return;
    }
    install_run_clip(held ? run_clip_halved() : run_clip_full());
    held_swing_half_ = held;
    if (clip_player_ != nullptr) {
        clip_player_->clear_caches();
    }
    if (tree_ != nullptr) {
        tree_->clear_caches();
    }
}

void PlayerModel::hold_inspect_pose(double delta) {
    const double target = inspect_pose_ ? 1.0 : 0.0;
    const double seconds = inspect_pose_ ? PlayerModelDetail::kInspectRaiseSeconds
                                         : PlayerModelDetail::kInspectLowerSeconds;
    inspect_share_ += std::clamp(target - inspect_share_, -delta / seconds, delta / seconds);
    const String arm_name = inspect_arm();
    if (held_pivot_ != nullptr && arm_name == held_arm_name()) {
        const double shoulder =
            main_hand_filled()
                ? PlayerModelDetail::kHeldArmPitch * inspect_sign() * (1.0 - inspect_share_)
                : 0.0;
        held_pivot_->set_rotation_degrees(Vector3(shoulder, 0.0, 0.0));
    }
    if (!clip_rest_.has(arm_name)) {
        return;
    }
    Node3D* const arm = owner_ != nullptr
                            ? Object::cast_to<Node3D>(owner_->find_child(arm_name, true, false))
                            : nullptr;
    if (arm == nullptr) {
        return;
    }
    const Quaternion base = PlayerModelDetail::rest_of(clip_rest_, arm_name);
    arm->set_quaternion(base * Quaternion(Vector3(1, 0, 0),
                                          Math::deg_to_rad(inspect_pitch_ * inspect_share_) *
                                              inspect_sign()));
    if (inspect_share_ > 0.0) {
        return;
    }
    pose_held_arm(main_hand_filled());
}

void PlayerModel::on_swung(double strength) {
    if (hand_swing_ > 0.0 && swing_pivot_ != nullptr) {
        restart_swing_ = swing_pivot_->get_quaternion();
        restart_chest_ = chest_pivot_ != nullptr ? chest_pivot_->get_quaternion() : Quaternion();
        restart_other_ = other_pivot_ != nullptr ? other_pivot_->get_quaternion() : Quaternion();
        restart_blend_ = 0.0;
    }
    hand_swing_ = 1.0;
    hand_swing_strength_ = std::clamp(strength, 0.0, 1.0);
    scripted_frame_ = true;
}

void PlayerModel::apply_hand_swing(double delta) {
    if (swing_pivot_ == nullptr) {
        return;
    }
    hand_swing_ = std::max(hand_swing_ - delta / PlayerModelDetail::kHandSwingSeconds, 0.0);
    const double progress = 1.0 - hand_swing_;
    double blend = 1.0;
    if (restart_blend_ < 1.0) {
        restart_blend_ = std::min(restart_blend_ + delta / PlayerModelDetail::kHandSwingBlend, 1.0);
        blend = Math::smoothstep(0.0, 1.0, restart_blend_);
    }
    const double strength = hand_swing_strength_;
    const double towards = inspect_sign();
    const double snap = std::sin((1.0 - std::pow(1.0 - progress, 4.0)) * Math_PI);
    const double carry = std::sin(progress * Math_PI);
    const double hold = 1.0 - Math::smoothstep(PlayerModelDetail::kHandSwingReleaseStart,
                                               PlayerModelDetail::kHandSwingReleaseEnd, progress);
    const double rise =
        std::clamp(PlayerModelDetail::kHandSwingPitch * snap +
                       (PlayerModelDetail::kAimLevel - aim_pitch()) *
                           PlayerModelDetail::kHandSwingAim * carry,
                   -0.3, PlayerModelDetail::kHandSwingRiseMax) *
        strength;
    const double turn = std::sin(std::sqrt(progress) * 2.0 * Math_PI);
    const Quaternion stroke =
        Quaternion(Vector3(1, 0, 0), rise * towards) *
        Quaternion(Vector3(0, 1, 0),
                   PlayerModelDetail::kHandSwingYaw * turn * 2.0 * -towards *
                       PlayerModelDetail::kHandSwingLateral * strength) *
        Quaternion(Vector3(0, 0, 1),
                   (PlayerModelDetail::kHandSwingRoll * carry * hold *
                            PlayerModelDetail::kHandSwingLateral +
                        PlayerModelDetail::kHandSwingStartOut *
                            std::sin(std::min(progress / PlayerModelDetail::kHandSwingStartSpan,
                                              1.0) *
                                     Math_PI)) *
                       towards * strength);
    swing_pivot_->set_quaternion(blend < 1.0 ? restart_swing_.slerp(stroke, blend) : stroke);
    const double chest_angle = PlayerModelDetail::kChestTwist * turn * -towards *
                               PlayerModelDetail::kHandSwingLateral * strength;
    if (chest_pivot_ != nullptr) {
        const Quaternion chest(Vector3(0, 1, 0), chest_angle);
        chest_pivot_->set_quaternion(blend < 1.0
                                         ? restart_chest_.slerp(chest, blend)
                                         : chest);
    }
    if (other_pivot_ != nullptr) {
        const Quaternion other(Vector3(1, 0, 0), -chest_angle * towards);
        other_pivot_->set_quaternion(blend < 1.0
                                         ? restart_other_.slerp(other, blend)
                                         : other);
    }
}
