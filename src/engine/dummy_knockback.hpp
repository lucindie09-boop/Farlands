#ifndef FARLANDS_ENGINE_DUMMY_KNOCKBACK_HPP
#define FARLANDS_ENGINE_DUMMY_KNOCKBACK_HPP

// -----------------------------------------------------------------------------
// The training dummy's combat movement: vanilla 1.8.8's knockback, gravity and drag.
//
// The game's half is `src/godot_bindings/dummy.cpp`, which is the K-key pose clone's host body.
// Its numbers are vanilla's, in blocks a tick at 20 ticks a second, and this header is that
// arithmetic with the world taken out: the caller resolves the move against the voxels, and this
// says what the motion becomes.
//
// One punch, in the game's order:
//   * a hit inside the first ten ticks of the hurt window is fully resisted -- no damage, no
//     knockback -- which is what stops a held click from stacking 0.4 every swing;
//   * otherwise the window opens at twenty ticks, the current motion halves on every axis, and
//     0.4 blocks a tick goes along the line between the two bodies' feet (not the attacker's
//     facing), with 0.4 up capped at 0.4;
//   * the sprint bonus is added after that cap, so a sprinting hit can launch higher than 0.4.
//
// One tick, after the move: gravity, then the vertical drag, then the horizontal drag read from
// the PRE-move on-ground state -- vanilla reads it before moving, so the launch tick keeps the
// ground's 0.546 instead of the air's 0.91, which is a quarter of the flight -- then the
// per-axis cull below 0.005.
//
// What V1 does not have: the body itself. This is the rule a V1 dummy would run, and the run
// prints its numbers; no V1 body stands on the ground yet.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"

#include <cmath>
#include <cstdint>

namespace farlands::engine::dummy {

inline constexpr double kTickRate = 20.0;
inline constexpr double kTick = 1.0 / kTickRate;
// Vanilla's own constants, the game's names.
inline constexpr double kGravity = 0.08;
inline constexpr double kDragAir = 0.91;
inline constexpr double kDragGround = 0.6 * 0.91;  // 0.546: standard slipperiness x 0.91
inline constexpr double kVerticalDrag = 0.98;
inline constexpr double kVelocityCutoff = 0.005;
inline constexpr double kKnockbackSpeed = 0.4;
inline constexpr int32_t kHurtWindow = 20;
inline constexpr int32_t kHurtResistWindow = 10;
// Two bodies in the same place have no line to push along, so the game draws one at random.
inline constexpr double kCoincident = 1e-8;

// A body's motion, in blocks a tick.
struct Motion {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

// What one punch leaves behind: whether it was resisted, the motion after it, and the hurt
// window's new count.
struct Hit {
    bool resisted = false;
    Motion motion{};
    int32_t hurt_ticks = 0;
};

// One punch. `jitter` is the direction the game draws at random when the two bodies share an
// x/z; the caller passes what it drew, so a test can pin the answer.
[[nodiscard]] inline Hit hit_by(const Motion& motion, int32_t hurt_ticks,
                                const farlands::Vec3& victim_feet,
                                const farlands::Vec3& attacker_feet, const Motion& extra,
                                const farlands::Vec3& jitter) {
    Hit out;
    out.motion = motion;
    out.hurt_ticks = hurt_ticks;
    if (hurt_ticks > kHurtResistWindow) {
        out.resisted = true;
        return out;
    }
    double dx = static_cast<double>(victim_feet.x) - static_cast<double>(attacker_feet.x);
    double dz = static_cast<double>(victim_feet.z) - static_cast<double>(attacker_feet.z);
    const double length_squared = dx * dx + dz * dz;
    if (length_squared < kCoincident) {
        dx = static_cast<double>(jitter.x);
        dz = static_cast<double>(jitter.z);
        const double length = std::sqrt(dx * dx + dz * dz);
        if (length < kCoincident) {
            // A jitter of nothing is still no direction: the punch lands and pushes nowhere.
            dx = 0.0;
            dz = 0.0;
        } else {
            dx /= length;
            dz /= length;
        }
    } else {
        const double length = std::sqrt(length_squared);
        dx /= length;
        dz /= length;
    }
    out.motion.x = motion.x * 0.5 + dx * kKnockbackSpeed;
    out.motion.y = motion.y * 0.5 + kKnockbackSpeed;
    out.motion.z = motion.z * 0.5 + dz * kKnockbackSpeed;
    if (out.motion.y > kKnockbackSpeed) out.motion.y = kKnockbackSpeed;
    // The sprint bonus comes after the cap, so a sprinting hit can launch higher than 0.4.
    out.motion.x += extra.x;
    out.motion.y += extra.y;
    out.motion.z += extra.z;
    out.hurt_ticks = kHurtWindow;
    return out;
}

// One tick's gravity and drag, after the caller has moved the body and zeroed the axes it hit.
// `was_on_ground` is the state the PREVIOUS tick left, not the floor probe after this move.
[[nodiscard]] inline Motion drag(const Motion& motion, bool was_on_ground) {
    Motion out;
    out.y = (motion.y - kGravity) * kVerticalDrag;
    const double factor = was_on_ground ? kDragGround : kDragAir;
    out.x = motion.x * factor;
    out.z = motion.z * factor;
    if (std::fabs(out.x) < kVelocityCutoff) out.x = 0.0;
    if (std::fabs(out.y) < kVelocityCutoff) out.y = 0.0;
    if (std::fabs(out.z) < kVelocityCutoff) out.z = 0.0;
    return out;
}

// The sprint bonus a sprinting attacker adds: half a block a tick along their facing, and a tenth
// up. Walking adds nothing in vanilla, which is what `sprinting` false says.
[[nodiscard]] inline Motion sprint_bonus(bool sprinting, double yaw) {
    Motion out;
    if (!sprinting) return out;
    out.x = std::sin(yaw) * 0.5;
    out.z = std::cos(yaw) * 0.5;
    out.y = 0.1;
    return out;
}

// The hurt window after one tick: it counts down to zero and stops there.
[[nodiscard]] inline int32_t tick_hurt(int32_t hurt_ticks) {
    return hurt_ticks > 0 ? hurt_ticks - 1 : 0;
}

}  // namespace farlands::engine::dummy

#endif  // FARLANDS_ENGINE_DUMMY_KNOCKBACK_HPP
