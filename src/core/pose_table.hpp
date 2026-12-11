#ifndef FARLANDS_CORE_POSE_TABLE_HPP
#define FARLANDS_CORE_POSE_TABLE_HPP

// -----------------------------------------------------------------------------
// The walk and run poses, baked into a table a crowd can read.
//
// `mob_rig` poses one body from a phase, a cosine per limb. A crowd of bodies that each
// evaluate several cosines a frame costs more arithmetic than it is worth, and the game
// bakes the same cycle into tables for its batched pass. This is that bake: one table per
// gait, 32 steps of the cycle plus the closing sample so a lookup at phase 1 reads the
// same as phase 0, and a linear sample between steps.
//
// The bake reads `mob_rig`'s own amplitudes, so a table and the single body's cosine agree
// at every step; a test checks exactly that.
// -----------------------------------------------------------------------------

#include "core/mob_rig.hpp"

#include <array>
#include <cmath>
#include <cstddef>

namespace VoxelEngine {
namespace mob_rig {

inline constexpr int kPoseSteps = 32;

// One gait's cycle: the legs' and the arms' angle at each step, in radians.
struct PoseTable {
    std::array<float, kPoseSteps + 1> leg{};
    std::array<float, kPoseSteps + 1> arm{};
    // 0 for walk, 1 for run: what the table was baked at.
    float gait = 0.0f;
    // The whole cycle in seconds, for a caller that advances its own clock.
    double seconds = kCycleSeconds;
};

// The angle the single body's own pose gives at `phase` (0..1) for a whole walk, in
// radians: the table's source. The body's own formula is the benchmark -- a cosine half a
// radian either way for the legs, and the arms the other way and a little less far.
[[nodiscard]] inline double leg_angle_at(double phase) {
    return 0.5 * std::sin(phase * 6.283185307179586);
}

[[nodiscard]] inline double arm_angle_at(double phase) {
    return -0.8 * leg_angle_at(phase);
}

// Bakes the cycle. `amplitude` scales both limb angles -- the run's clip swings wider than
// the walk's, and the crowd's own retargeted body may swing less.
[[nodiscard]] inline PoseTable bake_pose_table(float amplitude = 1.0f, bool run = false) {
    PoseTable table;
    table.gait = run ? 1.0f : 0.0f;
    const double scale = static_cast<double>(amplitude);
    const double gait = run ? 1.5 : 1.0;
    for (int i = 0; i <= kPoseSteps; ++i) {
        const double phase = static_cast<double>(i) / static_cast<double>(kPoseSteps);
        table.leg[static_cast<std::size_t>(i)] =
            static_cast<float>(leg_angle_at(phase) * scale * gait);
        table.arm[static_cast<std::size_t>(i)] =
            static_cast<float>(arm_angle_at(phase) * scale * gait);
    }
    return table;
}

// One limb's angle at `phase` (wrapping), between the two nearest steps. A phase of 1 reads
// step 0's value, so a caller can let the phase run without wrapping it itself.
[[nodiscard]] inline float sample(const std::array<float, kPoseSteps + 1>& track, double phase) {
    // A negative phase wraps like any other, so a caller can step the phase backwards.
    const double wrapped = phase - std::floor(phase);
    const double scaled = wrapped * static_cast<double>(kPoseSteps);
    const int index = static_cast<int>(scaled);
    const float t = static_cast<float>(scaled - static_cast<double>(index));
    const std::size_t a = static_cast<std::size_t>(index % kPoseSteps);
    const std::size_t b = static_cast<std::size_t>((index + 1) % kPoseSteps);
    return track[a] + (track[b] - track[a]) * t;
}

} // namespace mob_rig
} // namespace VoxelEngine

#endif // FARLANDS_CORE_POSE_TABLE_HPP
