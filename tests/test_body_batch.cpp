// The crowd's arithmetic: the baked pose table, the retargeting scale and the blend tree.
// Plain numbers, so no body and no GPU.

#include "doctest.h"

#include "core/clip_blend.hpp"
#include "core/clip_retarget.hpp"
#include "core/pose_table.hpp"

namespace rig = VoxelEngine::mob_rig;

TEST_CASE("a baked table agrees with the single body's cosine at every step") {
    const rig::PoseTable table = rig::bake_pose_table();
    for (int i = 0; i <= rig::kPoseSteps; ++i) {
        const double phase = static_cast<double>(i) / static_cast<double>(rig::kPoseSteps);
        CHECK(table.leg[static_cast<std::size_t>(i)] == doctest::Approx(rig::leg_angle_at(phase)));
        CHECK(table.arm[static_cast<std::size_t>(i)] == doctest::Approx(rig::arm_angle_at(phase)));
    }
    // The closing sample is the opening one, so a phase of 1 reads phase 0.
    CHECK(table.leg[rig::kPoseSteps] == doctest::Approx(table.leg[0]).epsilon(1e-6));
}

TEST_CASE("sampling a table wraps and interpolates") {
    const rig::PoseTable table = rig::bake_pose_table();
    CHECK(rig::sample(table.leg, 0.0) == doctest::Approx(table.leg[0]));
    CHECK(rig::sample(table.leg, 1.0) == doctest::Approx(table.leg[0]).epsilon(1e-5));
    CHECK(rig::sample(table.leg, 2.25) == doctest::Approx(rig::sample(table.leg, 0.25)));
    const double half = rig::sample(table.leg, 0.5 / static_cast<double>(rig::kPoseSteps));
    CHECK(half == doctest::Approx(0.5 * (table.leg[0] + table.leg[1])).epsilon(1e-6));
    // A negative phase is a wrapped one, not a still limb.
    CHECK(std::fabs(rig::sample(table.leg, -0.25)) > 0.0f);
}

TEST_CASE("the run table swings wider than the walk") {
    const rig::PoseTable walk = rig::bake_pose_table(1.0f, false);
    const rig::PoseTable run = rig::bake_pose_table(1.0f, true);
    float walk_peak = 0.0f;
    float run_peak = 0.0f;
    for (int i = 0; i <= rig::kPoseSteps; ++i) {
        walk_peak = std::max(walk_peak, std::fabs(walk.leg[static_cast<std::size_t>(i)]));
        run_peak = std::max(run_peak, std::fabs(run.leg[static_cast<std::size_t>(i)]));
    }
    CHECK(run_peak > walk_peak * 1.4f);
    CHECK(run.gait == 1.0f);
}

TEST_CASE("a shorter body turns the same clip further") {
    CHECK(farlands::retarget::retarget_scale(1.0f, 0.75f) == doctest::Approx(1.0f / 0.75f));
    CHECK(farlands::retarget::retarget_scale(1.0f, 1.0f) == doctest::Approx(1.0f));
    // A body with no bone keeps the angle it was given.
    CHECK(farlands::retarget::retarget_scale(1.0f, 0.0f) == doctest::Approx(1.0f));
}

TEST_CASE("a track's name names its part") {
    using farlands::retarget::Part;
    CHECK(farlands::retarget::part_from_name("LeftUpLeg") == Part::kLegLeft);
    CHECK(farlands::retarget::part_from_name("mixamorig:RightUpLeg") == Part::kLegRight);
    CHECK(farlands::retarget::part_from_name("leg_l") == Part::kLegLeft);
    CHECK(farlands::retarget::part_from_name("RightArm") == Part::kArmRight);
    CHECK(farlands::retarget::part_from_name("Head") == Part::kHead);
    CHECK(farlands::retarget::part_from_name("Hips") == Part::kRoot);
    CHECK(farlands::retarget::part_from_name("tail") == Part::kCount);
    CHECK(farlands::retarget::part_from_name("") == Part::kCount);
}

TEST_CASE("retargeting keeps the parts the body has and drops the rest") {
    using farlands::retarget::Part;
    std::array<float, static_cast<std::size_t>(Part::kCount)> lengths{};
    lengths[static_cast<std::size_t>(Part::kRoot)] = 0.9f;
    lengths[static_cast<std::size_t>(Part::kLegLeft)] = 0.75f;
    lengths[static_cast<std::size_t>(Part::kLegRight)] = 0.75f;
    lengths[static_cast<std::size_t>(Part::kHead)] = 0.45f;
    const std::vector<std::string_view> names{"Hips", "LeftUpLeg", "tail", "Head"};
    const auto tracks = farlands::retarget::retarget(names, 1.0f, lengths);
    CHECK(tracks.size() == 3);
    if (tracks.size() == 3) {
        CHECK(tracks[0].part == Part::kRoot);
        CHECK(tracks[1].part == Part::kLegLeft);
        CHECK(tracks[1].scale == doctest::Approx(1.0f / 0.75f));
        CHECK(tracks[2].part == Part::kHead);
    }
    // The body has no arm in this table, so an arm track is dropped, not played on a leg.
    CHECK(farlands::retarget::retarget({"LeftArm"}, 1.0f, lengths).empty());
}

TEST_CASE("the blend tree sums to one at every speed") {
    for (double speed = 0.0; speed <= 15.0; speed += 0.5) {
        const rig::BlendWeights w = rig::blend_for_speed(speed);
        CHECK(w.idle() + w.walk() + w.run() == doctest::Approx(1.0).epsilon(1e-5));
        CHECK(w.idle() >= 0.0f);
        CHECK(w.walk() >= 0.0f);
        CHECK(w.run() >= 0.0f);
    }
    const rig::BlendWeights still = rig::blend_for_speed(0.0);
    CHECK(still.idle() == doctest::Approx(1.0));
    CHECK(still.walk() == doctest::Approx(0.0));
    const rig::BlendWeights walking = rig::blend_for_speed(rig::kFullSwingSpeed);
    CHECK(walking.walk() == doctest::Approx(1.0));
    CHECK(walking.idle() == doctest::Approx(0.0));
    const rig::BlendWeights running = rig::blend_for_speed(2.0 * rig::kFullSwingSpeed);
    CHECK(running.run() == doctest::Approx(1.0));
    // Between the two, the run fades in and the walk fades out.
    const rig::BlendWeights middle = rig::blend_for_speed(1.5 * rig::kFullSwingSpeed);
    CHECK(middle.run() == doctest::Approx(0.5));
    CHECK(middle.walk() == doctest::Approx(0.5));
}

TEST_CASE("a running clip plays faster and swings wider") {
    const rig::BlendWeights walking = rig::blend_for_speed(rig::kFullSwingSpeed);
    const rig::BlendWeights running = rig::blend_for_speed(2.0 * rig::kFullSwingSpeed);
    CHECK(running.time_scale > walking.time_scale);
    const double walk_angle = rig::blended_limb_angle(walking, 0.25);
    const double run_angle = rig::blended_limb_angle(running, 0.25);
    CHECK(std::fabs(run_angle) == doctest::Approx(std::fabs(walk_angle) * 1.5));
    // An idle body's limb does not move.
    const rig::BlendWeights still = rig::blend_for_speed(0.0);
    CHECK(rig::blended_limb_angle(still, 0.25) == doctest::Approx(0.0));
}
