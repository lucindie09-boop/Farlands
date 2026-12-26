#ifndef FARLANDS_VK_PLAYER_BODY_STRIKE_HPP
#define FARLANDS_VK_PLAYER_BODY_STRIKE_HPP

// -----------------------------------------------------------------------------
// The third-person body's strike, as numbers: the game's own curve
// (`PlayerModel::apply_hand_swing`) and the three turns it writes on the arm, the chest and the
// other shoulder.
//
// Split out of `vk_player_body.cpp` at the 500-line cap, and kept together because the body's
// clock, its draw and its re-punch all need the same arithmetic: the game's stroke is ONE
// quaternion on one pivot, so a punch that lands mid-stroke is a slerp out of the pose it
// interrupted, and the boxes then read the three angles back out of the blended turn.
//
// Every number is `PlayerModelDetail`'s (`src/godot_bindings/player_model_internal.hpp`).
// -----------------------------------------------------------------------------

#include "render/player_animation.hpp"

#include <algorithm>
#include <cmath>

namespace vk1 {
namespace detail {
namespace stroke {

using VoxelEngine::player_anim::Quat;

using VoxelEngine::player_anim::multiply;
using VoxelEngine::player_anim::slerp;

inline constexpr double kPi = 3.14159265358979323846;

// The strike, every number from `PlayerModelDetail`, under the game's own name.
inline constexpr double kSeconds = 0.3;        // kHandSwingSeconds
inline constexpr double kPitch = 1.2;          // kHandSwingPitch
inline constexpr double kYaw = 0.2;            // kHandSwingYaw
inline constexpr double kRoll = 0.4;           // kHandSwingRoll
inline constexpr double kAim = 0.75;           // kHandSwingAim
inline constexpr double kRiseMax = 2.6;        // kHandSwingRiseMax
inline constexpr double kRiseMin = -0.3;       // and the clamp's floor
inline constexpr double kLateral = -1.0;       // kHandSwingLateral
inline constexpr double kStartOut = 0.15;      // kHandSwingStartOut
inline constexpr double kStartSpan = 0.2;      // kHandSwingStartSpan
inline constexpr double kReleaseStart = 0.45;  // kHandSwingReleaseStart
inline constexpr double kReleaseEnd = 0.8;     // kHandSwingReleaseEnd
inline constexpr double kAimLevel = 0.7;       // kAimLevel
inline constexpr double kChestTwist = 0.2;     // kChestTwist
// A punch that lands mid-stroke blends out of the pose it interrupted over this long
// (`kHandSwingBlend`, the game's `on_swung`).
inline constexpr double kBlendSeconds = 0.05;  // kHandSwingBlend
// The holding hand's own 18 degrees (`PlayerModel::pose_held_arm`), on the main hand's side:
// `PlayerModel::inspect_sign()` is -1 for the player's rig.
inline constexpr double kHeldArmPitch = 18.0 * kPi / 180.0;
inline constexpr double kInspectSign = -1.0;

// The engine's own ease, which the strike's release uses: 0 below `lo`, 1 above `hi`.
inline double smoothstep(double lo, double hi, double x) {
    if (hi <= lo) {
        return x < lo ? 0.0 : 1.0;
    }
    const double t = std::clamp((x - lo) / (hi - lo), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// A turn about one axis, in the game's own quaternion order (x, y, z, w).
inline Quat axis_turn(int axis, double angle) {
    const double half = 0.5 * angle;
    const double sine = std::sin(half);
    return Quat{axis == 0 ? sine : 0.0, axis == 1 ? sine : 0.0, axis == 2 ? sine : 0.0,
                std::cos(half)};
}

// The three turns a box takes as one quaternion, in the order `vk_player_body_geometry` applies
// them: the roll about Z innermost, then the yaw about Y, then the pitch about X -- the game's own
// Qx * Qy * Qz (`PlayerModel::apply_hand_swing`'s stroke).
inline Quat euler_turn(double pitch, double yaw, double roll) {
    return multiply(multiply(axis_turn(0, pitch), axis_turn(1, yaw)), axis_turn(2, roll));
}

// The strike's five angles for a progress, a strength and an aim pitch -- the game's own
// curve (`PlayerModel::apply_hand_swing`), term for term: the rise snaps to its peak about a
// sixth of the way in on `1 - (1 - t)^4`, the aim bell rides `carry`, the roll's bell carries
// the elbow inward and its start-out lobe opens the arm, the yaw is one turn of a sine on the
// square root of the progress, and the chest's twist answers it. `aim_pitch` is the game's own
// sign -- the aim's elevation with the camera's flipped, so a level aim is 0.
//
// It is a free function and not a read of the body because a mob's blow plays the same stroke:
// `ThirdPersonBody::stroke` hands it the press's own progress and the aim, a mob's pose hands
// it the attack clock's.
struct Angles {
    double pitch = 0.0;  // about X: the rise, and the aim the blow is made at
    double yaw = 0.0;    // about Y: the body's twist, which the attacking arm takes twice
    double roll = 0.0;   // about Z: the elbow leading through the middle of the stroke
    double chest = 0.0;  // the chest's twist, which the other arm answers
    double other = 0.0;  // the other arm's own pitch
};

inline Angles strike(double progress, double strength, double aim_pitch) {
    // `PlayerModel::inspect_sign()`: -1, the main hand's side. Every sign of the stroke runs
    // through it, so a rig that faces the other way punches forward on the same turn the other way.
    const double towards = kInspectSign;
    const double snap = std::sin((1.0 - std::pow(1.0 - progress, 4.0)) * kPi);
    const double carry = std::sin(progress * kPi);
    const double hold = 1.0 - smoothstep(kReleaseStart, kReleaseEnd, progress);
    const double rise =
        std::clamp(kPitch * snap + (kAimLevel - aim_pitch) * kAim * carry, kRiseMin, kRiseMax) *
        strength;
    const double turn = std::sin(std::sqrt(progress) * 2.0 * kPi);
    Angles out;
    out.pitch = rise * towards;
    out.yaw = kYaw * turn * 2.0 * -towards * kLateral * strength;
    out.roll = (kRoll * carry * hold * kLateral +
                kStartOut * std::sin(std::min(progress / kStartSpan, 1.0) * kPi)) *
               towards * strength;
    out.chest = kChestTwist * turn * -towards * kLateral * strength;
    out.other = -out.chest * towards;
    return out;
}

// Those three angles back out of that quaternion, which is exact while cos(yaw) is not zero -- a
// body part's yaw never comes near a quarter turn. The slots are the rotation about X (the
// pitch), about Y (the yaw) and about Z (the roll): `pitch` is atan2(-m12, m22), `yaw` is
// asin(m02). Swapping the first two reads an X turn as a yaw -- which is what made the held
// arm's lift and the punch's rise land on the wrong axis.
inline void turns_of(const Quat& q, double& pitch, double& yaw, double& roll) {
    const double m00 = 1.0 - 2.0 * (q.y * q.y + q.z * q.z);
    const double m01 = 2.0 * (q.x * q.y - q.w * q.z);
    const double m02 = 2.0 * (q.x * q.z + q.w * q.y);
    const double m12 = 2.0 * (q.y * q.z - q.w * q.x);
    const double m22 = 1.0 - 2.0 * (q.x * q.x + q.y * q.y);
    pitch = std::atan2(-m12, m22);
    yaw = std::asin(std::clamp(m02, -1.0, 1.0));
    roll = std::atan2(-m01, m00);
}

} // namespace stroke
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_PLAYER_BODY_STRIKE_HPP
