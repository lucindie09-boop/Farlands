// The K-key clone's own body: vanilla 1.8.8 knockback, gravity, drag and hit throttling, ticked at
// 20 Hz and rendered between ticks.

#include "godot_bindings/dummy.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

#include "godot_bindings/cached_node.hpp"
#include "godot_bindings/chunk_manager.hpp"

using namespace godot;
using namespace VoxelEngine;

namespace {

// Two entities on the same x/z: vanilla jitters the shove's direction instead of dividing by zero.
constexpr double kCoincident = 1e-8;

}  // namespace

Dummy::Dummy() {
    // The script was a body on a Node3D with `set_script`, so its `_physics_process` ran because
    // the engine saw the script method; a native node has to ask for the ticks.
    set_physics_process(true);
}

void Dummy::_bind_methods() {
    ClassDB::bind_method(D_METHOD("_tick"), &Dummy::tick);
    ClassDB::bind_method(D_METHOD("apply_knockback", "attacker_position", "extra_velocity", "damage"),
                         &Dummy::apply_knockback, DEFVAL(Vector3(0, 0, 0)), DEFVAL(0.0));

    // The script's fields by their script names: they are read rather than written, so each has a
    // getter and no setter. The getters are bound because ADD_PROPERTY resolves its getter by name.
    ClassDB::bind_method(D_METHOD("get_motion_p"), &Dummy::get_motion_p);
    ClassDB::bind_method(D_METHOD("get_on_ground_p"), &Dummy::get_on_ground_p);
    ClassDB::bind_method(D_METHOD("get_pos_p"), &Dummy::get_pos_p);
    ClassDB::bind_method(D_METHOD("get_prev_pos_p"), &Dummy::get_prev_pos_p);
    ClassDB::bind_method(D_METHOD("get_hurt_resistant_ticks_p"), &Dummy::get_hurt_resistant_ticks_p);
    ClassDB::bind_method(D_METHOD("get_accum_p"), &Dummy::get_accum_p);

    ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "_motion"), "", "get_motion_p");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_on_ground"), "", "get_on_ground_p");
    ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "_pos"), "", "get_pos_p");
    ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "_prev_pos"), "", "get_prev_pos_p");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_hurt_resistant_ticks"), "", "get_hurt_resistant_ticks_p");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "_accum"), "", "get_accum_p");
}

void Dummy::_ready() {
    // Same node path the C++ side uses (break_block/place_block). Cached as an instance ID: a
    // World/ChunkManager rebuild frees the node while this body lives on.
    cache_object(chunk_manager_id_,
                 Object::cast_to<ChunkManager>(get_node_or_null(NodePath("/root/Main/ChunkManager"))));
    // The node is positioned BEFORE it enters the tree (the spawner does that so this snapshot is
    // the spawn point), then the interpolation renders around it every frame.
    pos_ = get_global_position();
    prev_pos_ = pos_;
}

ChunkManager* Dummy::chunk_manager() {
    ChunkManager* manager = resolve_cached<ChunkManager>(chunk_manager_id_);
    if (manager == nullptr) {
        // `cached_node.hpp`'s contract: an ID that no longer resolves is cleared, and the caller
        // re-resolves from the scene once. The script kept the pointer it read in `_ready`, so a
        // rebuilt world left it with a freed node; this is the same lookup, made safe.
        manager = Object::cast_to<ChunkManager>(get_node_or_null(NodePath("/root/Main/ChunkManager")));
        cache_object(chunk_manager_id_, manager);
    }
    return manager;
}

Vector3 Dummy::body_box() {
    return Vector3(static_cast<real_t>(kWidth), static_cast<real_t>(kHeight),
                   static_cast<real_t>(kWidth));
}

void Dummy::_physics_process(double delta) {
    if (chunk_manager() == nullptr) return;
    // Fixed 20 Hz accumulator: vanilla ticks the entity 20 times per second, so the velocity math
    // below is per-tick regardless of render framerate. Clamp catch-up after a stall (e.g. window
    // minimized) to a few ticks.
    accum_ = std::min(accum_ + delta, kTick * kCatchUpTicks);
    while (accum_ >= kTick) {
        accum_ -= kTick;
        prev_pos_ = pos_;
        tick();
    }
    // Render interpolation (same scheme as the player sim): the node sits at the lerp of the last
    // two tick positions by the partial tick remaining, so the dummy glides smoothly between 20 Hz
    // physics steps.
    set_global_position(prev_pos_.lerp(pos_, static_cast<real_t>(accum_ / kTick)));
}

void Dummy::tick() {
    ChunkManager* manager = chunk_manager();
    if (manager == nullptr) return;
    // Resolve the full 3-axis sweep against the voxel world. The engine returns the clamped
    // position and which axes collided; vanilla zeroes colliding axes' velocities (horizontal on
    // wall hits, vertical on landing/ceiling hits), so mirror that.
    //
    // The horizontal drag factor must be read from the PRE-move on-ground state (the state left by
    // the previous tick), not from the floor probe after the move -- otherwise the launch tick of a
    // knockback uses air drag 0.91 instead of ground drag 0.546 and the dummy over-flies by ~25-30%.
    const bool was_on_ground = on_ground_;
    const Dictionary res = manager->resolve_voxel_collision(pos_, motion_, body_box());
    pos_ = static_cast<Vector3>(res.get("position", pos_));
    if (static_cast<bool>(res.get("collided_x", false))) motion_.x = 0.0f;
    if (static_cast<bool>(res.get("collided_y", false))) motion_.y = 0.0f;
    if (static_cast<bool>(res.get("collided_z", false))) motion_.z = 0.0f;
    on_ground_ = static_cast<bool>(res.get("on_floor", false));

    // Gravity + drag, applied after the move like vanilla.
    motion_.y -= static_cast<real_t>(kGravity);
    motion_.y *= static_cast<real_t>(kVerticalDrag);
    const real_t drag = was_on_ground ? static_cast<real_t>(kDragGround) : static_cast<real_t>(kDragAir);
    motion_.x *= drag;
    motion_.z *= drag;

    // Per-tick velocity cull.
    const real_t cutoff = static_cast<real_t>(kVelocityCutoff);
    if (std::abs(motion_.x) < cutoff) motion_.x = 0.0f;
    if (std::abs(motion_.y) < cutoff) motion_.y = 0.0f;
    if (std::abs(motion_.z) < cutoff) motion_.z = 0.0f;

    // Hurt resistance ticks down once per entity tick.
    if (hurt_resistant_ticks_ > 0) --hurt_resistant_ticks_;
}

void Dummy::apply_knockback(const Vector3& attacker_position, const Vector3& extra_velocity,
                            double /*damage*/) {
    // Inside the first 10 ticks of the hurt-resistance window a repeat hit of equal damage is fully
    // resisted -- no knockback. This is what stops spam/hold-clicking from stacking 0.4 every swing.
    if (hurt_resistant_ticks_ > kHurtResistWindow) {
        UtilityFunctions::print(String("Dummy punch resisted (i-frames: ") +
                                String::num_int64(hurt_resistant_ticks_) + " ticks left)");
        return;
    }
    hurt_resistant_ticks_ = kMaxHurtResistantTime;
    Vector3 dir(pos_.x - attacker_position.x, 0.0f, pos_.z - attacker_position.z);
    if (dir.length_squared() < static_cast<real_t>(kCoincident)) {
        // Vanilla jitters the direction randomly when attacker and victim share the same x/z.
        dir = Vector3(static_cast<real_t>(UtilityFunctions::randf_range(-1.0, 1.0)), 0.0f,
                      static_cast<real_t>(UtilityFunctions::randf_range(-1.0, 1.0)))
                  .normalized();
    } else {
        dir = dir.normalized();
    }
    const real_t speed = static_cast<real_t>(kKnockbackSpeed);
    motion_.x = motion_.x * 0.5f + dir.x * speed;
    motion_.y = motion_.y * 0.5f + speed;
    motion_.z = motion_.z * 0.5f + dir.z * speed;
    motion_.y = std::min(motion_.y, speed);
    // The sprint bonus is added after the base knockback (and its vertical cap), so the dummy's
    // launch can exceed 0.4 vertically.
    motion_ += extra_velocity;
    UtilityFunctions::print(String("Dummy punched: motion=") + UtilityFunctions::str(motion_) +
                            " (on_ground=" + String(on_ground_ ? "true" : "false") + ")");
}
