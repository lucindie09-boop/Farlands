#ifndef FARLANDS_VK_PLAYER_BODY_MOTION_HPP
#define FARLANDS_VK_PLAYER_BODY_MOTION_HPP

// -----------------------------------------------------------------------------
// The third-person body's three small motions, as pure rules with their own state.
//
// Each is a rule the game's own body has and V1's did not, kept out of `vk_player_body.cpp` so
// the number it produces can be read (and reasoned about) without a box, an eye or a frame:
//
//   * the IDLE layer: `Idle.anim` is not a standing pose but a small arm roll ADDED OVER the
//     walk (`docs/gui-notes.md`, the blend tree: `AnimationNodeAdd2` at a fixed weight of 1, so
//     it plays standing and walking alike and the legs are never a channel of it),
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

// The idle's two numbers. The amplitude is `Idle.anim`'s own track, measured as 0 to 3.4
// degrees outward (`docs/gui-notes.md`), over the 3.5 s cycle the same note names. The cycle is
// a sine rather than the clip's sampled keys: the clip is a Godot resource no V1 run can read,
// and a 3.4-degree sway is one number either way.
inline constexpr double kIdleRollRadians = 3.4 * 3.14159265358979323846 / 180.0;
inline constexpr double kIdleCycleSeconds = 3.5;
// The torso's catch-up time: a first-order lag reaching ~99% in four of these, which is the
// order of the game's body-yaw lag (and short enough that a turn never reads as a delay).
inline constexpr double kTorsoLagSeconds = 0.15;
// The hurt lean's window: `src/engine/player_damage.hpp`'s `kHurtAnimTime`, ten ticks at 20 Hz.
inline constexpr double kHurtWindowSeconds = 10.0 / 20.0;
// A whole body leans less than a view does: 14 degrees is the view's own recoil
// (`kHurtLeanMaxRadians`), and a body tipped that far reads as falling over.
inline constexpr double kHurtBodyLeanRadians = 6.0 * 3.14159265358979323846 / 180.0;

// The idle layer's clock. `roll` is the angle to add to the arms' own roll: the main arm takes
// it, the off arm the same amount the other way, which is the mirrored hang the note describes.
struct IdleSway {
    double seconds = 0.0;
    double roll = 0.0;

    void advance(double dt) {
        seconds += dt;
        if (!(kIdleCycleSeconds > 0.0)) return;
        const double phase = seconds / kIdleCycleSeconds;
        roll = kIdleRollRadians * std::sin(phase * 2.0 * 3.14159265358979323846);
    }
};

// The torso's yaw as it follows the body's. `angle` is kept wrapped to (-pi, pi] against the
// target, so a turn through the +/-pi seam is a short turn and not a whole spin.
struct TorsoLag {
    double angle = 0.0;
    bool started = false;

    double step(double target_yaw, double dt) {
        if (!started) {
            // The first frame is not a turn: the torso starts where the body is.
            angle = target_yaw;
            started = true;
            return angle;
        }
        constexpr double kPi = 3.14159265358979323846;
        const double two_pi = 2.0 * kPi;
        double delta = target_yaw - angle;
        while (delta > kPi) delta -= two_pi;
        while (delta < -kPi) delta += two_pi;
        if (kTorsoLagSeconds > 0.0) {
            const double share = 1.0 - std::exp(-dt / kTorsoLagSeconds);
            angle += delta * share;
        } else {
            angle = target_yaw;
        }
        return angle;
    }
    void reset() {
        angle = 0.0;
        started = false;
    }
};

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
