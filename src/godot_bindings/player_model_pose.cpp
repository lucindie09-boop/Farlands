// The pose and light half of the native PlayerModel. The walk amount and its two clocks
// are the same numbers the script integrated; the baked tables are what a goblin crowd's
// native pass reads (Bodies::set_pose_tables / pose_crowd), so a batched body keeps its
// exact pose without a GDScript frame.

#include "godot_bindings/player_model.hpp"

#include "godot_bindings/bodies.hpp"
#include "godot_bindings/player_model_internal.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>

using namespace godot;

namespace {

std::unordered_map<std::string, std::string>& pose_tables_baked() {
    static std::unordered_map<std::string, std::string> baked;
    return baked;
}

std::unordered_map<int64_t, int64_t>& fed_frame() {
    static std::unordered_map<int64_t, int64_t> fed;
    return fed;
}

std::string key_of(const String& value) { return std::string(value.utf8().get_data()); }

}  // namespace

void PlayerModel::animate_body(double delta) {
    if (native_frame_) {
        return;
    }
    if (pose_native_) {
        advance_native_pose(delta);
        return;
    }
    if (tree_ == nullptr) {
        return;
    }
    if (!tree_->is_active()) {
        tree_->set_active(true);
    }
    const double target =
        std::clamp(walk_speed() / PlayerModelDetail::kFullSwingSpeed, 0.0, 1.0);
    swing_ += (target - swing_) *
              (1.0 - std::pow(1.0 - PlayerModelDetail::kSwingEase,
                               delta * PlayerModelDetail::kTickRate));
    if (swing_ < 0.002) {
        swing_ = 0.0;
    }
    clip_ = swing_ > 0.0 ? "run" : "idle";
    const double rate = swing_ * full_swing_rate();
    if (swing_ != swing_set_ || rate != rate_set_) {
        swing_set_ = swing_;
        rate_set_ = rate;
        tree_->set("parameters/blend/blend_amount", swing_);
        tree_->set("parameters/timescale/scale", rate);
    }
}

void PlayerModel::advance_native_pose(double delta) {
    if (tree_ != nullptr && tree_->is_active()) {
        tree_->set_active(false);
    }
    const double target =
        std::clamp(walk_speed() / PlayerModelDetail::kFullSwingSpeed, 0.0, 1.0);
    swing_ += (target - swing_) *
              (1.0 - std::pow(1.0 - PlayerModelDetail::kSwingEase,
                               delta * PlayerModelDetail::kTickRate));
    if (swing_ < 0.002) {
        swing_ = 0.0;
    }
    clip_ = swing_ > 0.0 ? "run" : "idle";
    idle_time_ += delta;
    run_time_ += delta * swing_ * full_swing_rate();
    native_posed_ = true;
}

Dictionary PlayerModel::batch_timing() const {
    Dictionary timing;
    timing["tick_rate"] = PlayerModelDetail::kTickRate;
    timing["full_swing_speed"] = PlayerModelDetail::kFullSwingSpeed;
    timing["swing_ease"] = PlayerModelDetail::kSwingEase;
    timing["cycle_seconds"] = PlayerModelDetail::kCycleSeconds;
    timing["light_ease"] = PlayerModelDetail::kLightEaseTime;
    timing["light_refresh"] = PlayerModelDetail::kLightRefreshSeconds;
    timing["light_snap"] = PlayerModelDetail::kLightSnap;
    timing["feed_seconds"] = PlayerModelDetail::kHandFeedSeconds;
    return timing;
}

double PlayerModel::walk_speed() {
    if (speed_owner_resolved_) {
        if (speed_owner_ == nullptr) {
            return 0.0;
        }
        const Vector3 known = speed_owner_->call("get_velocity");
        return Vector2(known.x, known.z).length() * PlayerModelDetail::kTickRate;
    }
    speed_owner_ = resolve_speed_owner();
    speed_owner_resolved_ = true;
    if (speed_owner_ == nullptr) {
        return 0.0;
    }
    const Vector3 velocity = speed_owner_->call("get_velocity");
    return Vector2(velocity.x, velocity.z).length() * PlayerModelDetail::kTickRate;
}

Node* PlayerModel::resolve_speed_owner() {
    Node* node = owner_ != nullptr ? owner_ : this;
    while (node != nullptr) {
        if (node->has_method("get_velocity")) {
            return node;
        }
        node = node->get_parent();
    }
    return nullptr;
}

double PlayerModel::full_swing_rate() const {
    const double length = run_clip_.is_valid() ? run_clip_->get_length()
                                               : PlayerModelDetail::kCycleSeconds;
    return length / PlayerModelDetail::kCycleSeconds;
}

bool PlayerModel::has_rotation_track(const Ref<Animation>& clip,
                                     const String& part) const {
    if (clip.is_null()) {
        return false;
    }
    const int32_t count = clip->get_track_count();
    for (int32_t track = 0; track < count; ++track) {
        if (clip->track_get_type(track) != Animation::TYPE_ROTATION_3D) {
            continue;
        }
        if (String(clip->track_get_path(track)).get_file() == part) {
            return true;
        }
    }
    return false;
}

PackedFloat32Array PlayerModel::pose_table(const Array& parts,
                                           const Ref<Animation>& clip,
                                           bool as_delta) const {
    PackedFloat32Array out;
    const int32_t part_count = static_cast<int32_t>(parts.size());
    out.resize(static_cast<int64_t>(part_count) * PlayerModelDetail::kPoseSamples * 4);
    for (int32_t p = 0; p < part_count; ++p) {
        const String part = parts[p];
        int32_t track = -1;
        if (clip.is_valid()) {
            const int32_t count = clip->get_track_count();
            for (int32_t i = 0; i < count; ++i) {
                if (clip->track_get_type(i) != Animation::TYPE_ROTATION_3D) {
                    continue;
                }
                if (String(clip->track_get_path(i)).get_file() == part) {
                    track = i;
                    break;
                }
            }
        }
        const Quaternion rest = PlayerModelDetail::rest_of(clip_rest_, part);
        for (int32_t s = 0; s < PlayerModelDetail::kPoseSamples; ++s) {
            const double at = clip.is_valid()
                                  ? clip->get_length() * static_cast<double>(s) /
                                        static_cast<double>(PlayerModelDetail::kPoseSamples)
                                  : 0.0;
            Quaternion q = rest;
            if (track >= 0) {
                const Variant value = clip->rotation_track_interpolate(track, at);
                if (value.get_type() == Variant::QUATERNION) {
                    q = value;
                }
            }
            if (as_delta) {
                q = rest.inverse() * q;
            }
            const int32_t base =
                (p * PlayerModelDetail::kPoseSamples + s) * 4;
            out[base] = q.x;
            out[base + 1] = q.y;
            out[base + 2] = q.z;
            out[base + 3] = q.w;
        }
    }
    return out;
}

void PlayerModel::bake_pose_tables(const Array& parts) {
    const String key = rig_clip_key();
    if (key.is_empty() || !ClassDB::class_has_method("Bodies", "set_pose_tables")) {
        return;
    }
    auto& baked = pose_tables_baked();
    auto found = baked.find(key_of(key));
    if (found != baked.end()) {
        pose_rig_ = String(found->second.c_str());
        pose_native_ = true;
        return;
    }
    const Ref<AnimationLibrary> library = clip_library();
    if (library.is_null()) {
        return;
    }
    const Ref<Animation> idle = library->get_animation("idle");
    const Ref<Animation> full = run_clip_full();
    const Ref<Animation> halved = run_clip_halved();
    if (idle.is_null() || full.is_null() || halved.is_null()) {
        return;
    }
    PackedStringArray names;
    PackedFloat32Array rest;
    const int32_t count = static_cast<int32_t>(parts.size());
    rest.resize(static_cast<int64_t>(count) * 4);
    for (int32_t p = 0; p < count; ++p) {
        const String part = parts[p];
        names.push_back(part);
        const Quaternion q = PlayerModelDetail::rest_of(clip_rest_, part);
        const int32_t base = p * 4;
        rest[base] = q.x;
        rest[base + 1] = q.y;
        rest[base + 2] = q.z;
        rest[base + 3] = q.w;
    }
    const PackedFloat32Array idle_delta = pose_table(parts, idle, true);
    const PackedFloat32Array run_full = pose_table(parts, full, false);
    const PackedFloat32Array run_half = pose_table(parts, halved, false);
    PackedByteArray animated;
    animated.resize(count);
    for (int32_t p = 0; p < count; ++p) {
        const String part = parts[p];
        animated[p] = (has_rotation_track(full, part) || has_rotation_track(idle, part)) ? 1 : 0;
    }
    pose_rig_ = key + String("|") + String(",").join(names);
    const int64_t stored = Bodies::set_pose_tables(
        pose_rig_, names, rest, run_full, idle_delta, animated,
        PlayerModelDetail::kPoseSamples, full->get_length(), idle->get_length());
    Bodies::set_pose_tables(pose_rig_ + "|half", names, rest, run_half, idle_delta, animated,
                            PlayerModelDetail::kPoseSamples, halved->get_length(),
                            idle->get_length());
    baked[key_of(key)] = key_of(pose_rig_);
    pose_native_ = stored > 0;
}

void PlayerModel::push_world_lighting(double delta) {
    if (body_material_.is_null() || chunk_manager_ == nullptr) {
        return;
    }
    feed_material(body_material_);
    const Vector3 at = owner_ != nullptr ? owner_->to_global(Vector3(0.0, body_height_, 0.0))
                                          : Vector3(0.0, body_height_, 0.0);
    if (arms_are_batched()) {
        const Vector3i here(static_cast<int32_t>(std::floor(at.x)),
                            static_cast<int32_t>(std::floor(at.y)),
                            static_cast<int32_t>(std::floor(at.z)));
        light_refresh_ -= delta;
        if (here != light_cell_ || light_refresh_ <= 0.0) {
            light_cell_ = here;
            light_refresh_ = PlayerModelDetail::kLightRefreshSeconds;
            const Variant light =
                chunk_manager_->call("get_light_at", here.x, here.y, here.z);
            if (light.get_type() == Variant::VECTOR4) {
                body_light_target_ = light;
            }
        }
    } else {
        const Variant light = chunk_manager_->call(
            "get_light_at", static_cast<int32_t>(std::floor(at.x)),
            static_cast<int32_t>(std::floor(at.y)), static_cast<int32_t>(std::floor(at.z)));
        if (light.get_type() == Variant::VECTOR4) {
            body_light_target_ = light;
        }
    }
    hand_feed_timer_ = std::max(hand_feed_timer_ - delta, 0.0);
    if (native_frame_) {
        return;
    }
    if (!body_light_ready_) {
        body_light_ = body_light_target_;
        body_light_ready_ = true;
    } else {
        body_light_ = ease_light(body_light_, body_light_target_, delta);
    }
    if (body_light_ != light_pushed_) {
        light_pushed_ = body_light_;
        for (int64_t i = 0; i < body_meshes_.size(); ++i) {
            MeshInstance3D* const mesh = Object::cast_to<MeshInstance3D>(body_meshes_[i]);
            if (mesh != nullptr) {
                mesh->set_instance_shader_parameter("item_light", body_light_);
            }
        }
    }
}

Vector4 PlayerModel::ease_light(const Vector4& current, const Vector4& target,
                                double delta) const {
    if (PlayerModelDetail::kLightEaseTime <= 0.0) {
        return target;
    }
    const Vector4 eased = current.lerp(
        target, 1.0 - std::exp(-delta / PlayerModelDetail::kLightEaseTime));
    if (std::abs(eased.x - target.x) < PlayerModelDetail::kLightSnap &&
        std::abs(eased.y - target.y) < PlayerModelDetail::kLightSnap &&
        std::abs(eased.z - target.z) < PlayerModelDetail::kLightSnap &&
        std::abs(eased.w - target.w) < PlayerModelDetail::kLightSnap) {
        return target;
    }
    return eased;
}

void PlayerModel::feed_material(const Ref<ShaderMaterial>& material) {
    if (material.is_null() || chunk_manager_ == nullptr) {
        return;
    }
    const int64_t key = material->get_instance_id();
    const int64_t frame = Engine::get_singleton()->get_process_frames();
    auto& fed = fed_frame();
    auto found = fed.find(key);
    if (found != fed.end() && found->second == frame) {
        return;
    }
    fed[key] = frame;
    chunk_manager_->call("apply_item_lighting", material);
}

namespace PlayerModelDetail {

void forget_material(int64_t id) { fed_frame().erase(id); }

}  // namespace PlayerModelDetail
