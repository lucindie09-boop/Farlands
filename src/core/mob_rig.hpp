#ifndef FARLANDS_MOB_RIG_HPP
#define FARLANDS_MOB_RIG_HPP

// -----------------------------------------------------------------------------
// The walk cycle, as numbers: how much of the walk is on, and how far a limb is turned.
//
// The game's body does not invent its stride. `assets/animations/Run.anim` is a clip at vanilla's
// FULL swing, and the `PlayerModel` blends it over a still rest pose by ONE number -- the walk
// amount -- so half the amount turns the legs half as far (40.1 degrees against 80.2). That number
// is Minecraft's own: the distance the body covers in a tick times four, capped at one, which at
// 20 ticks a second and 16 blocks a tick's worth of scale is `speed in blocks a second / 5`. The
// amount is eased 40 percent a tick toward its target, and the same amount is the clip's time
// scale, so a half walk also covers the cycle in twice the time.
//
// The amplitudes and the cycle are the ones the native body measures from its clip and rescales to
// vanilla: 80 degrees of leg, 57 of arm, 0.4716 s a cycle (`docs/engineering-record.md`: the clip's
// own base is 16.8 degrees at one cycle a second, rescaled at load). Each track is a cosine, so a
// limb's angle is a cosine of the phase, scaled by the amount.
//
// Godot-free: this is the arithmetic the player's body applies through an AnimationTree, and it is
// here because a body in V1 has no AnimationTree -- only part names and their boxes.
// -----------------------------------------------------------------------------

#include <cstddef>

namespace VoxelEngine {
namespace mob_rig {

// The world's tick rate: the sim, the ease and the clip's own clock all run at it.
inline constexpr double kTickRate = 20.0;
// Blocks a second at which the walk is whole: 0.25 blocks a tick, which is where vanilla's walk
// amount reaches 1.
inline constexpr double kFullSwingSpeed = 5.0;
// One pass of the run clip, seconds, at a whole walk.
inline constexpr double kCycleSeconds = 0.4716;
// How much of the way to the target one tick closes: 40 percent.
inline constexpr double kSwingEase = 0.4;
// The clip's amplitude for a whole walk, in degrees: vanilla's leg swing and its arm swing.
inline constexpr double kLegSwingDegrees = 80.0;
inline constexpr double kArmSwingDegrees = 57.0;

// One body's walk: how much of the walk is on (0..1), and how far into the clip it is (seconds).
struct Swing {
    double amount = 0.0;
    double run_time = 0.0;
};

// The amount a body moving at `blocks_per_second` on the ground wants: speed / 5, capped at 1.
[[nodiscard]] double amount_for_speed(double blocks_per_second) noexcept;

// The amount after `delta`, eased toward `target` by 40 percent a tick -- the game's own fade,
// which comes to rest in about 0.4 s.
[[nodiscard]] double ease(double amount, double target, double delta) noexcept;

// One frame of the cycle: the amount eases, then the clip's clock advances with the amount, so a
// half walk covers the cycle in twice the time.
void advance(Swing& swing, double target, double delta) noexcept;

// A limb's angle now, radians: positive is that limb forward (toward -Z, the model's front).
// The first leg and the second arm take this sign; the second leg and the first arm take its
// negative, which is what puts the legs and the arms in opposition.
[[nodiscard]] double leg_angle(const Swing& swing) noexcept;
[[nodiscard]] double arm_angle(const Swing& swing) noexcept;

// A point's height and depth after a turn about the model's right (X) axis: a leg or an arm swings
// forward and back, so the joint is its hip or shoulder and the turn is a pitch about that joint.
struct TurnedYZ {
    float y = 0.0f;
    float z = 0.0f;
};
[[nodiscard]] TurnedYZ turn_about_x(float y, float z, float joint_y, float joint_z,
                                    double angle) noexcept;

} // namespace mob_rig
} // namespace VoxelEngine

#endif // FARLANDS_MOB_RIG_HPP
