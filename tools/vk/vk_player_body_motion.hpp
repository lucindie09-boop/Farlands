#ifndef FARLANDS_VK_PLAYER_BODY_MOTION_HPP
#define FARLANDS_VK_PLAYER_BODY_MOTION_HPP

// -----------------------------------------------------------------------------
// The third-person body's three small motions, as pure rules with their own state.
//
// Each is a rule the game's own body has and V1's did not, kept out of `vk_player_body.cpp` so
// the number it produces can be read (and reasoned about) without a box, an eye or a frame:
//
//   * the IDLE layer, which is now the baked `Idle.anim` delta itself (`render/player_animation.hpp`);
//   * the TORSO's own yaw, which lags the body's and catches up (the game's body-yaw lag: the
//     torso follows the aim, it does not snap to it),
//   * the HURT lean, whose curve is `src/engine/player_damage.hpp`'s `hurt_lean_angle` -- the
//     same rule the first-person view leans by, so a body seen from outside and the view from
//     inside cannot disagree about how long a hit's lean lasts.
//
// The idle and the lean are added to the walk; none of them touches the walk's phase or a foot.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstdint>

namespace vk1 {
namespace detail {

// The hurt lean's window: `src/engine/player_damage.hpp`'s `kHurtAnimTime`, ten ticks at 20 Hz.
inline constexpr double kHurtWindowSeconds = 10.0 / 20.0;
// A whole body leans less than a view does: 14 degrees is the view's own recoil
// (`kHurtLeanMaxRadians`), and a body tipped that far reads as falling over.
inline constexpr double kHurtBodyLeanRadians = 6.0 * 3.14159265358979323846 / 180.0;

// The hurt lean's window and the caller's amount. `set` restarts the window on a hit; `angle`
// is what the body is tipped by, in radians, positive backwards (the body faces -Z).
struct HurtLean {
    double window = 0.0;  // 1 the instant a hit lands, 0 when the window closes
    float amount = 0.0f;  // 0..1, the caller's last `set_hurt`

    void set(float value) {
        if (!(value > 0.0f)) return;
        amount = value > 1.0f ? 1.0f : value;
        window = 1.0;
    }
    void advance(double dt) {
        if (kHurtWindowSeconds <= 0.0) {
            window = 0.0;
            return;
        }
        window -= dt / kHurtWindowSeconds;
        if (window < 0.0) window = 0.0;
    }
    [[nodiscard]] double angle() const;
    void reset() {
        window = 0.0;
        amount = 0.0f;
    }
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_PLAYER_BODY_MOTION_HPP
