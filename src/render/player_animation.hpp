#ifndef FARLANDS_RENDER_PLAYER_ANIMATION_HPP
#define FARLANDS_RENDER_PLAYER_ANIMATION_HPP

// -----------------------------------------------------------------------------
// The player body's blend, as arithmetic over the baked clip tables.
//
// It is the game's tree, in the game's order (`PlayerModel::build_tree`):
//
//     rest --slerp(swing)--> run --time scale--> blend --*idle--> output
//
// so the walk is `rest.slerp(run, weight)`, the idle is multiplied on the RIGHT of it, and the
// run's phase advances by the walk's own weight: one cycle every 0.4716 s at full speed. The
// tables are `player_animations.hpp`, baked from the two `.anim` files by
// `tools/bake_player_animations.py`; the run in them is already at vanilla's full swing and its
// loop is already closed, and the idle is already a delta from the rest pose.
//
// No engine types: a body, a test or a tool can read the same rule without an engine.
// -----------------------------------------------------------------------------

#include "render/player_animations.hpp"

#include <cmath>
#include <cstddef>

namespace VoxelEngine {
namespace player_anim {

// One quaternion, in the game's (x, y, z, w) order.
struct Quat {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double w = 1.0;
};

// One full leg cycle at a full walk: the game's own 0.4716 s. The run clip is one second long,
// so its time scale is `kRunLength / kCycleSeconds` and the phase's own rate is that over the
// length -- which cancels to this number.
inline constexpr double kCycleSeconds = 0.4716;
// The main hand's run swing is halved while it carries something (`kHeldArmSwing`).
inline constexpr double kHeldArmSwing = 0.5;

inline Quat multiply(const Quat& a, const Quat& b) {
    return Quat{
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

inline Quat normalize(const Quat& q) {
    const double length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (!(length > 0.0)) return Quat{};
    return Quat{q.x / length, q.y / length, q.z / length, q.w / length};
}

// The shortest turn from `a` to `b`, `t` of the way. The tables are dense enough that a linear
// blend would nearly do, but the game slerps its keys and a half-weight walk must not shrink.
inline Quat slerp(const Quat& a, Quat b, double t) {
    double dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (dot < 0.0) {
        b = Quat{-b.x, -b.y, -b.z, -b.w};
        dot = -dot;
    }
    if (dot > 0.9995) {
        return normalize(Quat{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                              a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t});
    }
    const double theta = std::acos(dot > 1.0 ? 1.0 : dot);
    const double sine = std::sin(theta);
    const double wa = std::sin((1.0 - t) * theta) / sine;
    const double wb = std::sin(t * theta) / sine;
    return normalize(Quat{a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb,
                          a.w * wa + b.w * wb});
}

inline Sample table_sample(const Sample* const table, int part, double phase) {
    double wrapped = phase - std::floor(phase);
    const double scaled = wrapped * static_cast<double>(kSamples);
    const int index = static_cast<int>(scaled) % kSamples;
    const int next = (index + 1) % kSamples;
    const double t = scaled - std::floor(scaled);
    const Sample& a = table[static_cast<std::size_t>(part) * kSamples +
                            static_cast<std::size_t>(index)];
    const Sample& b = table[static_cast<std::size_t>(part) * kSamples +
                            static_cast<std::size_t>(next)];
    const Quat blended = slerp(Quat{a.x, a.y, a.z, a.w}, Quat{b.x, b.y, b.z, b.w}, t);
    return Sample{static_cast<float>(blended.x), static_cast<float>(blended.y),
                  static_cast<float>(blended.z), static_cast<float>(blended.w)};
}

// The body's turn for one part: rest blended toward the run by `swing`, then the idle's delta
// multiplied on the right. `half_run` is the holding arm's own clip (the game halves its swing
// rather than scaling the blend).
inline Quat part_pose(int part, double swing, double run_phase, double idle_phase,
                      bool half_run = false) {
    if (part < 0 || part >= kPartCount) return Quat{};
    const Quat rest{};
    Quat run = [&] {
        const Sample s = table_sample(&kRun[0][0], part, run_phase);
        return Quat{s.x, s.y, s.z, s.w};
    }();
    if (half_run) run = slerp(rest, run, kHeldArmSwing);
    const double weight = swing < 0.0 ? 0.0 : (swing > 1.0 ? 1.0 : swing);
    Quat pose = slerp(rest, run, weight);
    const Sample idle = table_sample(&kIdleDelta[0][0], part, idle_phase);
    pose = multiply(pose, Quat{idle.x, idle.y, idle.z, idle.w});
    return normalize(pose);
}

// One frame of the run's phase, 0..1. The clip's time scale is the walk amount times its length
// over the game's cycle, so the phase advances by the amount over that cycle regardless of the
// clip's own length.
inline double advance_run_phase(double phase, double swing, double delta) {
    if (!(kCycleSeconds > 0.0) || !(delta > 0.0)) return phase;
    double next = phase + delta * swing / kCycleSeconds;
    next -= std::floor(next);
    return next;
}

} // namespace player_anim
} // namespace VoxelEngine

#endif // FARLANDS_RENDER_PLAYER_ANIMATION_HPP
