#include "godot_bindings/mob_body.hpp"

#include <godot_cpp/core/class_db.hpp>

#include "engine/collision_resolver.hpp"
#include "engine/player_damage.hpp"
#include "godot_bindings/convert.hpp"

using namespace godot;
using namespace VoxelEngine;

void MobBody::_bind_methods() {
    ClassDB::bind_method(D_METHOD("reset", "position"), &MobBody::reset);
    ClassDB::bind_method(D_METHOD("step", "delta", "wish", "jump", "sprint", "sneak", "yaw",
                                  "speed_multiplier"),
                         &MobBody::step);
    ClassDB::bind_method(D_METHOD("get_position"), &MobBody::get_position);
    ClassDB::bind_method(D_METHOD("get_tick_position"), &MobBody::get_tick_position);
    ClassDB::bind_method(D_METHOD("get_velocity"), &MobBody::get_velocity);
    ClassDB::bind_method(D_METHOD("is_on_ground"), &MobBody::is_on_ground);
    ClassDB::bind_method(D_METHOD("is_in_water"), &MobBody::is_in_water);
    ClassDB::bind_method(D_METHOD("is_sneaking"), &MobBody::is_sneaking);
    ClassDB::bind_method(D_METHOD("is_sprinting"), &MobBody::is_sprinting);
    ClassDB::bind_method(D_METHOD("get_eye_height"), &MobBody::get_eye_height);
    ClassDB::bind_method(D_METHOD("set_step_height", "blocks"), &MobBody::set_step_height);
    ClassDB::bind_method(D_METHOD("get_step_height"), &MobBody::get_step_height);
    ClassDB::bind_method(D_METHOD("set_body_height", "blocks"), &MobBody::set_body_height);
    ClassDB::bind_method(D_METHOD("get_body_height"), &MobBody::get_body_height);
    ClassDB::bind_method(D_METHOD("body_size"), &MobBody::body_size);
    ClassDB::bind_method(D_METHOD("set_safe_fall_distance", "blocks"),
                         &MobBody::set_safe_fall_distance);
    ClassDB::bind_method(D_METHOD("get_safe_fall_distance"), &MobBody::get_safe_fall_distance);
    ClassDB::bind_method(D_METHOD("set_fall_damage_multiplier", "multiplier"),
                         &MobBody::set_fall_damage_multiplier);
    ClassDB::bind_method(D_METHOD("get_fall_damage_multiplier"),
                         &MobBody::get_fall_damage_multiplier);
    ClassDB::bind_method(D_METHOD("set_knockback_resistance", "resistance"),
                         &MobBody::set_knockback_resistance);
    ClassDB::bind_method(D_METHOD("get_knockback_resistance"),
                         &MobBody::get_knockback_resistance);
    ClassDB::bind_method(D_METHOD("set_armor_points", "points"), &MobBody::set_armor_points);
    ClassDB::bind_method(D_METHOD("get_armor_points"), &MobBody::get_armor_points);
    ClassDB::bind_method(D_METHOD("mitigate", "half_hearts"), &MobBody::mitigate);
    ClassDB::bind_method(D_METHOD("get_hurt_resist_ticks"), &MobBody::get_hurt_resist_ticks);
    ClassDB::bind_method(D_METHOD("get_air_ticks"), &MobBody::get_air_ticks);
    ClassDB::bind_method(D_METHOD("get_tick_count"), &MobBody::get_tick_count);
    ClassDB::bind_method(D_METHOD("set_tick_phase", "fraction"), &MobBody::set_tick_phase);
    ClassDB::bind_method(D_METHOD("shove", "attacker_position", "extra_velocity"),
                         &MobBody::shove);
    ClassDB::bind_method(D_METHOD("push", "velocity"), &MobBody::push);
    ClassDB::bind_method(D_METHOD("consume_damage"), &MobBody::consume_damage);
    ClassDB::bind_method(D_METHOD("is_liquid_at", "x", "y", "z"), &MobBody::is_liquid_at);
    ClassDB::bind_method(D_METHOD("is_solid_at", "x", "y", "z"), &MobBody::is_solid_at);
}

void MobBody::reset(const Vector3& position) {
    sim_.reset(convert::to_farlands(position));
}

void MobBody::step(double delta, const Vector3& wish, bool jump, bool sprint, bool sneak,
                   float yaw, float speed_multiplier) {
    if (resolver_ == nullptr) return;
    PlayerInput input;
    // The sim wants a flat, normalized wish direction: it is the same field the player
    // node fills from the movement keys, with a route's heading in place of keys.
    input.wish_direction = farlands::Vec3{wish.x, 0.0f, wish.z};
    if (input.wish_direction.length_squared() > 1.0f) {
        input.wish_direction = input.wish_direction.normalized();
    }
    input.move_forward_held = input.wish_direction.length_squared() > 1e-8f;
    input.jump_pressed = jump;
    // The sim runs its own fixed 20 Hz tick, and a physics frame is not one: a caller that
    // decides on the frame AFTER a tick (goblin.gd does, because its decision layer runs on
    // the ticks the body actually took) would have every one-frame jump press dropped before
    // a tick ever sampled it. That is 27 presses at a one-block step and no liftoff
    // (`nav_trace` 2026-11-28 15:02: feet 242, `next=(1,242,-14)`, `jumps=27`, `vy=-0.08` on
    // every sample). Queue it the way the player's own jump input is queued; a tick that
    // cannot use it (airborne) clears it there.
    if (jump) sim_.queue_jump();
    input.sprint_held = sprint;
    input.sneak_held = sneak;
    input.yaw = yaw;
    sim_.accumulate_and_tick(delta, input, *resolver_, step_height_, speed_multiplier);
}

Vector3 MobBody::get_position() const {
    return convert::to_godot(sim_.get_render_position(sim_.get_accumulator_fraction()));
}

Vector3 MobBody::get_tick_position() const {
    return convert::to_godot(sim_.get_position());
}

Vector3 MobBody::get_velocity() const {
    return convert::to_godot(sim_.get_velocity());
}

bool MobBody::is_on_ground() const {
    return sim_.is_on_floor();
}

bool MobBody::is_in_water() const {
    return sim_.is_in_water();
}

bool MobBody::is_sneaking() const {
    return sim_.is_sneaking();
}

bool MobBody::is_sprinting() const {
    return sim_.is_sprinting();
}

float MobBody::get_eye_height() const {
    return sim_.get_eye_height();
}

float MobBody::mitigate(float half_hearts) const {
    if (half_hearts <= 0.0f) return 0.0f;
    DamageSource source;
    source.kind = DamageKind::Generic;
    source.amount = half_hearts;
    DamageInputs inputs;
    inputs.armor_points = armor_points_;
    // Only the armor stage is at play: a mob does not block, has no potion and wears no
    // protection, and absorption is a buffer its own data would have to hold. The caps are
    // the chain's, so 20 points is the same wall for a mob as for the player.
    return reduce_damage(half_hearts, source, inputs).total;
}

int32_t MobBody::get_hurt_resist_ticks() const {
    return sim_.get_hurt_resist_ticks();
}

int32_t MobBody::get_air_ticks() const {
    return sim_.get_air_ticks();
}

int64_t MobBody::get_tick_count() const {
    return static_cast<int64_t>(sim_.get_tick_count());
}

bool MobBody::shove(const Vector3& attacker_position, const Vector3& extra_velocity) {
    return sim_.shove(convert::to_farlands(attacker_position),
                      convert::to_farlands(extra_velocity));
}

void MobBody::push(const Vector3& velocity) {
    sim_.push(convert::to_farlands(velocity));
}

float MobBody::consume_damage() {
    const DamageEvents events = sim_.consume_damage_events();
    // The raw fall figure is the HUD's, not the health's: the landing has already entered the
    // queue as a source and been resolved against the hurt window, so it is spent here.
    sim_.consume_pending_fall_damage();
    return events.health_delta;
}

bool MobBody::is_liquid_at(int32_t x, int32_t y, int32_t z) const {
    if (resolver_ == nullptr) return false;
    return resolver_->is_liquid_at(x, y, z);
}

bool MobBody::is_solid_at(int32_t x, int32_t y, int32_t z) const {
    if (resolver_ == nullptr) return false;
    return resolver_->is_solid_at(x, y, z);
}
