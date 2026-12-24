// `--clips-demo`: the baked pose tables, the retargeted tracks and the blend tree's weights
// at five speeds, printed -- with no window and no world. This is vk_crowd.cpp whole: the
// demo was all it held, helpers and all.

#include "src/client/probes/probes.hpp"

#include "src/client/mobs/vk_crowd.hpp"

#include "core/clip_blend.hpp"
#include "core/clip_retarget.hpp"
#include "core/pose_table.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

namespace rig = VoxelEngine::mob_rig;

// The player's body as the boxes give it: a leg 0.75 blocks long, an arm 0.60, a torso
// 0.60 and a head 0.45. The clip was authored for a body one block at the hip, so the legs
// are the track that changes most.
std::array<float, static_cast<std::size_t>(farlands::retarget::Part::kCount)> body_lengths() {
    using farlands::retarget::Part;
    std::array<float, static_cast<std::size_t>(Part::kCount)> lengths{};
    lengths[static_cast<std::size_t>(Part::kRoot)] = 0.90f;
    lengths[static_cast<std::size_t>(Part::kLegLeft)] = 0.75f;
    lengths[static_cast<std::size_t>(Part::kLegRight)] = 0.75f;
    lengths[static_cast<std::size_t>(Part::kArmLeft)] = 0.60f;
    lengths[static_cast<std::size_t>(Part::kArmRight)] = 0.60f;
    lengths[static_cast<std::size_t>(Part::kHead)] = 0.45f;
    return lengths;
}

float peak(const std::array<float, rig::kPoseSteps + 1>& track) {
    float out = 0.0f;
    for (float value : track) out = std::fabs(value) > std::fabs(out) ? value : out;
    return out;
}

} // namespace

int run_clips_demo() {
    const rig::PoseTable walk = rig::bake_pose_table();
    const rig::PoseTable run = rig::bake_pose_table(1.0f, true);
    std::printf("[v1] clips: %d steps a table, walk leg %.3f rad arm %.3f, run leg %.3f arm "
                "%.3f\n",
                rig::kPoseSteps, static_cast<double>(peak(walk.leg)),
                static_cast<double>(peak(walk.arm)), static_cast<double>(peak(run.leg)),
                static_cast<double>(peak(run.arm)));

    // The clip's own tracks, retargeted onto the body's lengths: one scale a part.
    const std::vector<std::string_view> tracks{"Hips", "LeftUpLeg", "RightUpLeg", "LeftArm",
                                               "RightArm", "Head"};
    const auto retargeted = farlands::retarget::retarget(tracks, 1.0f, body_lengths());
    std::printf("[v1] retarget: %zu of %zu tracks kept", retargeted.size(), tracks.size());
    for (const farlands::retarget::RetargetedTrack& track : retargeted) {
        std::printf(", %.*s x%.3f", static_cast<int>(track.source.size()), track.source.data(),
                    static_cast<double>(track.scale));
    }
    std::printf("\n");

    for (double speed : {0.0, 2.5, rig::kFullSwingSpeed, 7.5, 10.0}) {
        const rig::BlendWeights weights = rig::blend_for_speed(speed);
        const double angle = rig::blended_limb_angle(weights, 0.25);
        std::printf("[v1] blend: %.1f blocks/s idle %.2f walk %.2f run %.2f, time scale %.2f, "
                    "leg %.3f rad at quarter phase\n",
                    speed, static_cast<double>(weights.idle()),
                    static_cast<double>(weights.walk()), static_cast<double>(weights.run()),
                    weights.time_scale, angle);
    }
    return 0;
}

} // namespace detail
} // namespace vk1
