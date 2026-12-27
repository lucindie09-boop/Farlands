#include "engine/player_controller.hpp"
#include "engine/collision_resolver.hpp"
#include <algorithm>
#include <cmath>

namespace VoxelEngine {

// Receiving combat and the environmental hazards that feed it: the damage queue,
// the hurt-window resolution, knockback, and this tick's drown/suffocate/cactus
// sources. The movement tick that calls these is in player_controller.cpp.

void PlayerSim::queue_damage(const DamageSource& source) {
    if (source.amount > 0.0f) {
        incoming_damage_.push_back(source);
    }
}

DamageEvents PlayerSim::consume_damage_events() {
    DamageEvents events;
    events.health_delta = pending_health_damage_;
    events.amount = pending_hit_amount_;
    events.hurt = pending_hurt_;
    events.by_attacker = pending_hit_by_attacker_;
    events.attacker_position = pending_hit_attacker_;
    pending_health_damage_ = 0.0f;
    pending_hit_amount_ = 0.0f;
    pending_hurt_ = false;
    pending_hit_by_attacker_ = false;
    pending_hit_attacker_ = farlands::Vec3();
    // The fall-specific view is a slice of the same events, so draining the
    // unified events drains it too: the node reads this one path and no
    // accumulator is left growing unwatched.
    pending_fall_damage_ = 0;
    return events;
}

void PlayerSim::resolve_incoming_damage() {
    for (const DamageSource& source : incoming_damage_) {
        // Difficulty scales first, before the window: the window and the
        // reductions both see the amount the player would actually take on this
        // difficulty, which is what the game compares and stores.
        const float scaled = scale_by_difficulty(source.amount, damage_inputs_.difficulty);
        if (scaled <= 0.0f) {
            continue;  // peaceful, or a zero hit: nothing lands and no window opens
        }

        float to_reduce = scaled;
        bool full_hit = true;
        if (hurt_resist_ticks_ > kHurtResistWindow) {
            // Inside the first half of the window: a hit no larger than the one
            // that opened it is fully resisted, and a larger one lands only by
            // its excess -- with no feedback and without reopening the window.
            if (scaled <= last_damage_) {
                continue;
            }
            to_reduce = scaled - last_damage_;
            full_hit = false;
        }
        last_damage_ = scaled;

        DamageInputs inputs = damage_inputs_;
        inputs.absorption = absorption_;
        const DamageResult result = reduce_damage(to_reduce, source, inputs);

        // The size of the hit for feedback, before absorption split it: a hit
        // the yellow buffer soaked still reports its full weight.
        pending_hit_amount_ += result.total;
        if (result.health_delta > 0.0f) {
            pending_health_damage_ += result.health_delta;
            if (source.kind == DamageKind::Fall) {
                // The fall-specific view the fall accessor reports. Fall
                // amounts are whole half-hearts and the reduction is exact here,
                // so this is the same value the pre-model code queued.
                pending_fall_damage_ += static_cast<int>(std::lround(result.health_delta));
            }
        }
        if (result.absorption_delta > 0.0f) {
            absorption_ = std::max(0.0f, absorption_ - result.absorption_delta);
        }
        if (full_hit) {
            hurt_resist_ticks_ = kHurtResistTime;
            hurt_anim_ticks_ = kHurtAnimTime;
            pending_hurt_ = true;
            pending_hit_by_attacker_ = source.by_attacker;
            pending_hit_attacker_ = source.attacker_position;
            // A registered hit shoves the body only when it has an attacker: the
            // shove rides on a hit even when absorption ate all of it, and points
            // directly away from the attacker. Every source with no attacker -- a
            // landing, a drown, a cactus, fire -- is natural damage: it trips the
            // screen tilt but does not shove.
            if (source.by_attacker) {
                apply_knockback(knockback_direction(position_, source.attacker_position));
            }
        }
    }
    incoming_damage_.clear();
}

void PlayerSim::apply_knockback(const farlands::Vec3& direction) {
    // Only the horizontal push is what a body's weight resists. The vertical hop is not
    // scaled: a body with full resistance still leaves the ground, it just does not travel,
    // which is where the game draws the line too.
    const float push = KNOCKBACK_SPEED * (1.0f - knockback_resistance_);
    velocity_.x = velocity_.x * 0.5f + direction.x * push;
    velocity_.z = velocity_.z * 0.5f + direction.z * push;
    velocity_.y = velocity_.y * 0.5f + KNOCKBACK_SPEED;
    velocity_.y = std::min(velocity_.y, KNOCKBACK_SPEED);
}

bool PlayerSim::shove(const farlands::Vec3& attacker_position, const farlands::Vec3& extra_velocity) {
    // The gate a queued hit passes: inside the first half of the window the hit is
    // resisted outright, so a resisted shove neither moves the body nor opens
    // anything -- the same reason hold-clicking a dummy cannot stack knockback.
    if (hurt_resist_ticks_ > kHurtResistWindow) return false;
    hurt_resist_ticks_ = kHurtResistTime;
    hurt_anim_ticks_ = kHurtAnimTime;
    apply_knockback(knockback_direction(position_, attacker_position));
    // The sprint bonus rides after the base knockback and its vertical cap, so the
    // victim inherits the attacker's forward momentum -- the same order the combat
    // dummy applies it in.
    velocity_ += extra_velocity;
    return true;
}

void PlayerSim::apply_environmental_hazards(CollisionResolver& cr) {
    // The head cell: the eye's own cell, since drowning is about the EYE being
    // under a liquid, not the feet (a body on a submerged step is still drowning).
    const int32_t hx = static_cast<int32_t>(std::floor(position_.x));
    const int32_t hz = static_cast<int32_t>(std::floor(position_.z));
    const int32_t hy = static_cast<int32_t>(std::floor(position_.y + get_eye_height()));

    if (cr.is_liquid_at(hx, hy, hz)) {
        if (air_ticks_ > 0) --air_ticks_;
        // Out of air: one source per tick. The hurt window is what turns that
        // into a steady one-hit-per-window tick rather than a per-frame drain.
        if (air_ticks_ <= 0) {
            DamageSource drown;
            drown.kind = DamageKind::Drown;
            drown.amount = DROWN_DAMAGE;
            queue_damage(drown);
        }
    } else if (air_ticks_ < MAX_AIR) {
        air_ticks_ = std::min(MAX_AIR, air_ticks_ + AIR_REFILL_PER_TICK);
    }

    if (cr.is_suffocating_at(hx, hy, hz)) {
        DamageSource suffocate;
        suffocate.kind = DamageKind::Suffocate;
        suffocate.amount = SUFFOCATE_DAMAGE;
        queue_damage(suffocate);
    }

    // Contact hazards (cactus): the body's own box, so a mere touch of a side
    // counts while standing on the top face does not.
    const farlands::Vec3 size = body_size();
    const farlands::Aabb body(
        farlands::Vec3(position_.x - size.x * 0.5f, position_.y, position_.z - size.z * 0.5f), size);
    const int contact = cr.contact_damage_for_aabb(body);
    if (contact > 0) {
        DamageSource touch;
        touch.kind = DamageKind::Cactus;
        touch.amount = static_cast<float>(contact);
        queue_damage(touch);
    }
}

} // namespace VoxelEngine
