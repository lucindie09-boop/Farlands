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

// The game's stroke, term for term (`PlayerModel::apply_hand_swing`): the curve itself is
// `stroke::strike`'s, fed here with the press's progress, its strength and the aim's own
// elevation -- `pitch_` is positive up and the curve's `aim_pitch` is the game's flipped sign,
// so a strike made while looking up rises further.
ThirdPersonBody::Stroke ThirdPersonBody::stroke() const {
    const stroke::Angles blow =
        stroke::strike(1.0 - punch_, punch_strength_, -static_cast<double>(pitch_));
    Stroke out;
    out.pitch = blow.pitch;
    out.yaw = blow.yaw;
    out.roll = blow.roll;
    out.chest = blow.chest;
    out.other = blow.other;
    return out;
}

} // namespace detail
} // namespace vk1
