// The walk cycle and the clip retarget, from world/parity_beyond.hpp.
//
// What runs here is the game's own, all of it engine-free headers: `core/mob_rig` for the
// eased swing and the limb angles, `core/clip_blend` for the idle/walk/run weights, and
// `core/clip_retarget` + `core/pose_table` for the track matching, the scale and the
// baked cycle a crowd samples. The scenario is a scripted speed profile -- stand, walk,
// run, stop -- so every blend weight, eased amount, phase and angle is a number both
// legs compute from the same inputs.
//
// The game's side of this surface is the body's AnimationTree blend and the clip's own
// tracks; V1's is `MobDraw`'s part turns and the pose table. Neither is in this file on
// purpose: what is compared is the arithmetic underneath both, which is the part that
// can drift. The retarget's track list is fixed here, so a name that stops matching a
// part shows as a dropped track in the line, not as a silent pose change.

#include "world/parity_beyond_internal.hpp"

#include "core/clip_blend.hpp"
#include "core/clip_retarget.hpp"
#include "core/mob_rig.hpp"
#include "core/pose_table.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace VoxelEngine {
namespace parity_detail {
namespace {

// The speed profile, in blocks a second at each 20 Hz tick: a stand, a walk up to the
// full swing, a run past it, then a stop. The numbers cross every branch of
// `blend_for_speed` -- idle only, walk only, run fading in, and the clamps at both ends.
double speed_at(int32_t tick) {
    if (tick < 20) return 0.0;
    if (tick < 60) return 2.5;
    if (tick < 100) return mob_rig::kFullSwingSpeed;
    if (tick < 140) return 8.0;
    return 0.0;
}

} // namespace

int32_t anim_phase(std::string& out, BeyondParityReport& report) {
    // The retarget, once: the clip's track names against a body's part lengths. A track
    // whose name matches nothing -- and one whose part the body has no length for -- is
    // dropped, and the kept set is part of the compared text.
    const std::vector<std::string_view> names = {
        "Hips", "LeftUpLeg", "RightUpLeg", "LeftArm", "RightArm", "Head", "cape", "weapon"};
    const float clip_rest = 0.75f;
    std::array<float, static_cast<std::size_t>(farlands::retarget::Part::kCount)> lengths{};
    lengths[static_cast<std::size_t>(farlands::retarget::Part::kRoot)] = 0.9f;
    lengths[static_cast<std::size_t>(farlands::retarget::Part::kLegLeft)] = 0.75f;
    lengths[static_cast<std::size_t>(farlands::retarget::Part::kLegRight)] = 0.75f;
    lengths[static_cast<std::size_t>(farlands::retarget::Part::kArmLeft)] = 0.6f;
    lengths[static_cast<std::size_t>(farlands::retarget::Part::kArmRight)] = 0.6f;
    lengths[static_cast<std::size_t>(farlands::retarget::Part::kHead)] = 0.4f;
    const std::vector<farlands::retarget::RetargetedTrack> tracks =
        farlands::retarget::retarget(names, clip_rest, lengths);

    uint64_t track_hash = block_hash_detail::kOffsetBasis;
    for (const farlands::retarget::RetargetedTrack& track : tracks) {
        track_hash = block_hash_detail::mix(track_hash, static_cast<uint64_t>(track.part));
        track_hash = block_hash_detail::mix(track_hash, bits_of(track.scale));
    }
    add(out, "[parity] anim retarget tracks=%d of=%d clip_rest=%.2f hash=%016llx",
        static_cast<int>(tracks.size()), static_cast<int>(names.size()),
        static_cast<double>(clip_rest), static_cast<unsigned long long>(track_hash));

    // The two gaits' baked cycles, sampled the way a crowd's draw would.
    const mob_rig::PoseTable walk_table = mob_rig::bake_pose_table(1.0f, false);
    const mob_rig::PoseTable run_table = mob_rig::bake_pose_table(1.0f, true);

    mob_rig::Swing swing;
    uint64_t hash = block_hash_detail::kOffsetBasis;
    constexpr int32_t kTicks = 160;
    double phase = 0.0;
    int32_t lines = 0;

    for (int32_t tick = 0; tick < kTicks; ++tick) {
        const double speed = speed_at(tick);
        const mob_rig::BlendWeights weights = mob_rig::blend_for_speed(speed);
        mob_rig::advance(swing, mob_rig::amount_for_speed(speed), 1.0 / mob_rig::kTickRate);
        const double leg = mob_rig::leg_angle(swing);
        const double arm = mob_rig::arm_angle(swing);
        // The blend's own limb angle at the same phase, and the table's sample: three
        // answers to "how far is the leg turned" that must agree where they overlap.
        phase += (1.0 / mob_rig::kTickRate) * weights.time_scale / mob_rig::kCycleSeconds;
        const double blended_leg = mob_rig::blended_limb_angle(weights, phase, false);
        const float table_leg = mob_rig::sample(walk_table.leg, phase);
        const float table_arm = mob_rig::sample(run_table.arm, phase);

        hash = block_hash_detail::mix(hash, bits_of(static_cast<float>(speed)));
        hash = block_hash_detail::mix(hash, bits_of(static_cast<float>(swing.amount)));
        hash = block_hash_detail::mix(hash, bits_of(static_cast<float>(swing.run_time)));
        hash = block_hash_detail::mix(hash, bits_of(static_cast<float>(leg)));
        hash = block_hash_detail::mix(hash, bits_of(static_cast<float>(arm)));
        hash = block_hash_detail::mix(hash, bits_of(weights.idle()));
        hash = block_hash_detail::mix(hash, bits_of(weights.walk()));
        hash = block_hash_detail::mix(hash, bits_of(weights.run()));
        hash = block_hash_detail::mix(hash, bits_of(static_cast<float>(weights.time_scale)));
        hash = block_hash_detail::mix(hash, bits_of(static_cast<float>(blended_leg)));
        hash = block_hash_detail::mix(hash, bits_of(table_leg));
        hash = block_hash_detail::mix(hash, bits_of(table_arm));

        if (tick % 20 == 0 || tick == kTicks - 1) {
            add(out,
                "[parity] anim tick=%d speed=%.2f amount=%.4f run_time=%.4f leg=%.5f arm=%.5f "
                "idle=%.3f walk=%.3f run=%.3f ts=%.3f blended=%.5f table=%.5f hash=%016llx",
                tick, speed, swing.amount, swing.run_time, leg, arm, static_cast<double>(weights.idle()),
                static_cast<double>(weights.walk()), static_cast<double>(weights.run()),
                weights.time_scale, blended_leg, static_cast<double>(table_leg),
                static_cast<unsigned long long>(hash));
            ++lines;
        }
    }

    add(out, "[parity] anim final ticks=%d phase=%.4f amount=%.4f lines=%d hash=%016llx",
        kTicks, phase, swing.amount, lines, static_cast<unsigned long long>(hash));
    report.anim_ticks = kTicks;
    return lines;
}

} // namespace parity_detail
} // namespace VoxelEngine
