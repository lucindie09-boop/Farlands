#ifndef FARLANDS_VK_PLAYER_BODY_STRIKE_HPP
#define FARLANDS_VK_PLAYER_BODY_STRIKE_HPP

// -----------------------------------------------------------------------------
// The third-person body's strike, as numbers: the strike's own curve
// and the three turns it writes on the arm, the chest and the
// other shoulder.
//
// Split out of `vk_player_body.cpp` at the 500-line cap, and kept together because the body's
// clock, its draw and its re-punch all need the same arithmetic: the stroke is ONE
// quaternion on one pivot, so a punch that lands mid-stroke is a slerp out of the pose it
// interrupted, and the boxes then read the three angles back out of the blended turn.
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

// The strike's numbers, under their short names.
inline constexpr double kSeconds = 0.3;
inline constexpr double kPitch = 1.2;
inline constexpr double kYaw = 0.2;
inline constexpr double kRoll = 0.4;
inline constexpr double kAim = 0.75;
inline constexpr double kRiseMax = 2.6;
inline constexpr double kRiseMin = -0.3;       // the clamp's floor
inline constexpr double kLateral = -1.0;
inline constexpr double kStartOut = 0.15;
inline constexpr double kStartSpan = 0.2;
inline constexpr double kReleaseStart = 0.45;
inline constexpr double kReleaseEnd = 0.8;
inline constexpr double kAimLevel = 0.7;
inline constexpr double kChestTwist = 0.2;
// A punch that lands mid-stroke blends out of the pose it interrupted over this long.
inline constexpr double kBlendSeconds = 0.05;
// The holding hand's own 18 degrees, on the main hand's side:
// the inspect sign is -1 for the player's rig.
inline constexpr double kHeldArmPitch = 18.0 * kPi / 180.0;
inline constexpr double kInspectSign = -1.0;

// The shared ease, which the strike's release uses: 0 below `lo`, 1 above `hi`.
inline double smoothstep(double lo, double hi, double x) {
    if (hi <= lo) {
        return x < lo ? 0.0 : 1.0;
    }
    const double t = std::clamp((x - lo) / (hi - lo), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// A turn about one axis, in the quaternion order (x, y, z, w).
inline Quat axis_turn(int axis, double angle) {
    const double half = 0.5 * angle;
    const double sine = std::sin(half);
    return Quat{axis == 0 ? sine : 0.0, axis == 1 ? sine : 0.0, axis == 2 ? sine : 0.0,
                std::cos(half)};
}

// The three turns a box takes as one quaternion, in the order `vk_player_body_geometry` applies
// them: the roll about Z innermost, then the yaw about Y, then the pitch about X -- the
// stroke's own Qx * Qy * Qz.
inline Quat euler_turn(double pitch, double yaw, double roll) {
    return multiply(multiply(axis_turn(0, pitch), axis_turn(1, yaw)), axis_turn(2, roll));
}

// The strike's five angles for a progress, a strength and an aim pitch, term for term: the
// rise snaps to its peak about a
// sixth of the way in on `1 - (1 - t)^4`, the aim bell rides `carry`, the roll's bell carries
// the elbow inward and its start-out lobe opens the arm, the yaw is one turn of a sine on the
// square root of the progress, and the chest's twist answers it. `aim_pitch` is the aim's
// elevation with the camera's sign flipped, so a level aim is 0.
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
    // The inspect sign: -1, the main hand's side. Every sign of the stroke runs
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
