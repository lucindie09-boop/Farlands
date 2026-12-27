#ifndef FARLANDS_RENDER_WALK_SWING_HPP
#define FARLANDS_RENDER_WALK_SWING_HPP

#include <algorithm>
#include <cmath>

namespace VoxelEngine {

// The walk blend the third-person body is posed by, as arithmetic: how far a body is into
// its walk, and how fast that walk's cycle runs. Plain doubles and no engine types, so the
// ease is testable -- a body that snaps to full swing and one that eases into it look the
// same in a still picture and differ in every frame that leads to it.
//
// The game's own rule, from its viewmodel script's model half
// (`animate_body` / `advance_native_pose`):
//
//   target = clamp(walk_speed / kFullSwingSpeed, 0, 1)
//   swing += (target - swing) * (1 - pow(1 - kSwingEase, delta * kTickRate))
//   if (swing < 0.002) swing = 0
//
// `walk_speed` is in blocks per second; the caller passes the body's horizontal speed.

// The game's clock and ease. `kTickRate` is the 20 Hz tick the ease is measured in,
// `kFullSwingSpeed` the speed at which the blend reaches full, and `kSwingEase` the share
// of the gap one tick closes.
inline constexpr double kWalkTickRate = 20.0;
inline constexpr double kWalkFullSwingSpeed = 5.0;
inline constexpr double kWalkSwingEase = 0.4;
// One full leg cycle, in seconds, at full swing. The game reads the run clip's length and
// divides by this; the client has no clips, so the shipped length is the cycle itself.
inline constexpr double kWalkCycleSeconds = 0.4716;
// Below this the swing is zero: the ease never quite lands on its target.
inline constexpr double kWalkSwingFloor = 0.002;

// One frame of the blend. `delta` in seconds, `speed` in blocks per second.
[[nodiscard]] inline double step_walk_swing(double swing, double speed, double delta) {
    const double target =
        std::clamp(speed / kWalkFullSwingSpeed, 0.0, 1.0);
    if (delta > 0.0) {
        swing += (target - swing) *
                 (1.0 - std::pow(1.0 - kWalkSwingEase, delta * kWalkTickRate));
    }
    if (swing < kWalkSwingFloor) {
        swing = 0.0;
    }
    return swing;
}

// How fast the walk cycle runs for a given blend: the game's `full_swing_rate` is the run
// clip's length over one cycle, which is 1.0 for the shipped clip; the client's pose code
// plays the same rate.
[[nodiscard]] inline double walk_swing_rate(double swing) {
    return swing * (kWalkCycleSeconds / kWalkCycleSeconds);
}

// One frame of the leg cycle, in turns: `phase` runs 0..1 and wraps, so a caller can use
// sin(phase * 6.283) for a limb and never see a jump.
[[nodiscard]] inline double walk_phase(double phase, double swing, double delta) {
    double next = phase + delta * walk_swing_rate(swing);
    next -= std::floor(next);
    // `next` is in [0,1) unless it was exactly 1.0 before the floor, which floor fixes.
    return next < 0.0 ? 0.0 : next;
}

} // namespace VoxelEngine

#endif // FARLANDS_RENDER_WALK_SWING_HPP
