// The third-person body's strike: its clock, its five angles and the pose a re-punch keeps.
// See `vk_player_body_strike.hpp` for why it is a file of its own.

#include "src/client/player/vk_player_body.hpp"

#include "src/client/player/vk_player_body_strike.hpp"

#include <algorithm>
#include <cmath>

namespace vk1 {
namespace detail {

void ThirdPersonBody::swing_hand(double strength) {
    // A stroke that is still playing is where the game's `on_swung` keeps it: the pose at the
    // press, blended out of over the next 0.05 s instead of snapped away from.
    if (punch_ > 0.0) {
        const Stroke blow = stroke();
        const stroke::Quat q = stroke::euler_turn(blow.pitch, blow.yaw, blow.roll);
        restart_quat_[0] = q.x;
        restart_quat_[1] = q.y;
        restart_quat_[2] = q.z;
        restart_quat_[3] = q.w;
        restart_chest_ = blow.chest;
        restart_other_ = blow.other;
        restart_blend_ = 0.0;
    }
    punch_ = 1.0;
    punch_strength_ = std::clamp(strength, 0.0, 1.0);
}

// The game's stroke, term for term (`PlayerModel::apply_hand_swing`): the rise snaps to its peak
// about a sixth of the way in on `1 - (1 - t)^4`, the aim bell rides `carry`, the roll's bell
// carries the elbow inward and its start-out lobe opens the arm, the yaw is one turn of a sine on
// the square root of the progress, and the chest's twist answers it. `punch_` counts down from the
// press, so `progress` counts up from it.
ThirdPersonBody::Stroke ThirdPersonBody::stroke() const {
    const double progress = 1.0 - punch_;
    const double strength = punch_strength_;
    // `PlayerModel::inspect_sign()`: -1, the main hand's side. Every sign of the stroke runs
    // through it, so a rig that faces the other way punches forward on the same turn the other way.
    const double towards = stroke::kInspectSign;
    const double snap = std::sin((1.0 - std::pow(1.0 - progress, 4.0)) * stroke::kPi);
    const double carry = std::sin(progress * stroke::kPi);
    const double hold = 1.0 - stroke::smoothstep(stroke::kReleaseStart, stroke::kReleaseEnd, progress);
    // The game's `aim_pitch()` is the aim's elevation with the sign flipped, because `pitch_` is
    // the camera's own, positive up: a strike made while looking up rises further.
    const double aim_pitch = -static_cast<double>(pitch_);
    const double rise =
        std::clamp(stroke::kPitch * snap + (stroke::kAimLevel - aim_pitch) * stroke::kAim * carry,
                   stroke::kRiseMin, stroke::kRiseMax) *
        strength;
    const double turn = std::sin(std::sqrt(progress) * 2.0 * stroke::kPi);
    Stroke out;
    out.pitch = rise * towards;
    out.yaw = stroke::kYaw * turn * 2.0 * -towards * stroke::kLateral * strength;
    out.roll = (stroke::kRoll * carry * hold * stroke::kLateral +
                stroke::kStartOut *
                    std::sin(std::min(progress / stroke::kStartSpan, 1.0) * stroke::kPi)) *
               towards * strength;
    out.chest = stroke::kChestTwist * turn * -towards * stroke::kLateral * strength;
    out.other = -out.chest * towards;
    return out;
}

} // namespace detail
} // namespace vk1
