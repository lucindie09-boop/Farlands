#ifndef FARLANDS_CORE_CLIP_BLEND_HPP
#define FARLANDS_CORE_CLIP_BLEND_HPP

// -----------------------------------------------------------------------------
// The blend tree: three clips, one number that says how much of each.
//
// The game's body plays idle under walk under run, blended by how fast it is going:
// standing is all idle, a walk is walk, and past the walk's full speed the run clip fades
// in. V1's body has one cycle (`mob_rig`), so the tree is the weights and the time scale
// the clips would have been played at -- the numbers the game's animation tree would use, kept
// plain so a test can check them.
//
// The walk's weight is the swing amount itself (speed over the full-swing speed), and the
// run fades in over the same amount above it; idle is what is left, so the three always
// sum to one. The time scale is the walk clip's own: a half walk plays the cycle in twice
// the time, which is the same law the single body's phase follows.
// -----------------------------------------------------------------------------

#include "core/pose_table.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace VoxelEngine {
namespace mob_rig {

// Three clips, by name: the order a blend tree keeps them in.
enum class Clip : std::uint8_t { kIdle = 0, kWalk, kRun, kCount };

struct BlendWeights {
    float weight[static_cast<std::size_t>(Clip::kCount)] = {1.0f, 0.0f, 0.0f};
    // The clips' shared clock, relative to the walk clip's: 1 at a full walk.
    double time_scale = 1.0;

    [[nodiscard]] float idle() const { return weight[static_cast<std::size_t>(Clip::kIdle)]; }
    [[nodiscard]] float walk() const { return weight[static_cast<std::size_t>(Clip::kWalk)]; }
    [[nodiscard]] float run() const { return weight[static_cast<std::size_t>(Clip::kRun)]; }
};

// `run_speed` is where the run clip is whole; the game's own is twice the walk's full
// swing. A body slower than a whole walk keeps run at zero and idle as the remainder.
[[nodiscard]] inline BlendWeights blend_for_speed(double speed, double run_speed = 2.0 * kFullSwingSpeed) {
    BlendWeights out;
    const double walk = std::clamp(speed / kFullSwingSpeed, 0.0, 1.0);
    const double run = run_speed > 0.0 ? std::clamp((speed - kFullSwingSpeed) / (run_speed - kFullSwingSpeed), 0.0, 1.0) : 0.0;
    const float walk_weight = static_cast<float>(walk * (1.0 - run));
    out.weight[static_cast<std::size_t>(Clip::kWalk)] = walk_weight;
    out.weight[static_cast<std::size_t>(Clip::kRun)] = static_cast<float>(run);
    // What is left, clamped: the subtraction leaves a float-noise negative at the ends, and
    // a clip cannot have a negative share of the blend.
    out.weight[static_cast<std::size_t>(Clip::kIdle)] =
        std::max(0.0f, 1.0f - walk_weight - static_cast<float>(run));
    // A step's length is the limb's angle times its length, so a clip played faster covers
    // more ground: the time scale is the speed over a whole walk's speed.
    out.time_scale = std::clamp(speed / kFullSwingSpeed, 0.25, 2.0);
    return out;
}

// The angle three clips would give one limb at `phase`, each sampled at its own gait's
// amplitude. Idle holds the limb still, so its angle is zero.
[[nodiscard]] inline double blended_limb_angle(const BlendWeights& weights, double phase,
                                               bool arm = false) {
    const double walk = arm ? arm_angle_at(phase) : leg_angle_at(phase);
    const double run = walk * 1.5;  // the run clip's own wider swing
    return static_cast<double>(weights.walk()) * walk + static_cast<double>(weights.run()) * run;
}

} // namespace mob_rig
} // namespace VoxelEngine

#endif // FARLANDS_CORE_CLIP_BLEND_HPP
