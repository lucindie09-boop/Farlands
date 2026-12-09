// The walk cycle: the amount, its ease, the clip's clock and the two limb angles.
// Every expected number is the game's own constant worked out, not recorded from a run.

#include "doctest.h"

#include "core/mob_rig.hpp"

#include <cmath>

using VoxelEngine::mob_rig::Swing;
using VoxelEngine::mob_rig::advance;
using VoxelEngine::mob_rig::amount_for_speed;
using VoxelEngine::mob_rig::arm_angle;
using VoxelEngine::mob_rig::ease;
using VoxelEngine::mob_rig::kArmSwingDegrees;
using VoxelEngine::mob_rig::kCycleSeconds;
using VoxelEngine::mob_rig::kLegSwingDegrees;
using VoxelEngine::mob_rig::leg_angle;
using VoxelEngine::mob_rig::turn_about_x;

namespace {

bool near(double a, double b, double tolerance = 1e-6) { return std::fabs(a - b) < tolerance; }

double degrees(double radians) { return radians * 180.0 / 3.14159265358979323846; }

} // namespace

TEST_CASE("the walk amount is the speed over five, capped at one") {
    // Vanilla: the distance in a tick times four, which at 20 ticks is speed / 5.
    CHECK(near(amount_for_speed(5.0), 1.0));
    CHECK(near(amount_for_speed(2.5), 0.5));
    CHECK(near(amount_for_speed(1.0), 0.2));
    CHECK(near(amount_for_speed(0.0), 0.0));
    // A body standing still or backing up has no walk at all, and nothing caps over one.
    CHECK(near(amount_for_speed(-3.0), 0.0));
    CHECK(near(amount_for_speed(12.0), 1.0));
    // A goblin's own pace, 2.86 blocks a second, is 0.57 of the whole walk.
    CHECK(near(amount_for_speed(2.856), 2.856 / 5.0));
}

TEST_CASE("the amount eases 40 percent a tick, which is the game's fade to rest") {
    // One tick closes 40 percent: 0.4, then 0.64, then 0.784.
    CHECK(near(ease(0.0, 1.0, 0.05), 0.4));
    CHECK(near(ease(0.4, 1.0, 0.05), 0.64));
    CHECK(near(ease(0.64, 1.0, 0.05), 0.784));
    // Coming down is the same fade, not a cut.
    CHECK(near(ease(1.0, 0.0, 0.05), 0.6));
    // Within two thousandths the walk is off entirely, the game's own floor.
    CHECK(near(ease(0.001, 0.0, 0.05), 0.0));
    // No time, no change: a zero-length frame cannot move the walk.
    CHECK(near(ease(0.3, 1.0, 0.0), 0.3));
    // A whole second of easing is effectively there: (0.6)^20 is 3.6e-5.
    CHECK(ease(0.0, 1.0, 1.0) > 0.99);
}

TEST_CASE("the clip's clock runs with the walk, so half a walk takes twice as long") {
    Swing whole;
    whole.amount = 1.0;
    advance(whole, 1.0, kCycleSeconds);
    CHECK(near(whole.run_time, kCycleSeconds));
    // A whole cycle brings the same angle back: one cosine a cycle.
    CHECK(near(leg_angle(whole), leg_angle(Swing{1.0, 0.0})));

    // Half a walk covers half the cycle in the same time, and its legs turn half as far: the
    // record's 40.1 degrees against 80.2. Start at the phase's peak by easing a whole walk first.
    Swing half;
    half.amount = 1.0;
    advance(half, 0.5, 0.0);
    half.amount = 0.5;
    CHECK(near(degrees(leg_angle(half)), 40.0, 1e-4));
}

TEST_CASE("the legs take the cosine and the arms their own smaller one") {
    Swing swing;
    swing.amount = 1.0;
    // At the start of the cycle a limb is at its peak: 80 degrees of leg, 57 of arm.
    CHECK(near(degrees(leg_angle(swing)), kLegSwingDegrees, 1e-4));
    CHECK(near(degrees(arm_angle(swing)), kArmSwingDegrees, 1e-4));
    // A quarter cycle later the cosine is zero: both are straight down.
    swing.run_time = kCycleSeconds / 4.0;
    CHECK(near(leg_angle(swing), 0.0, 1e-6));
    CHECK(near(arm_angle(swing), 0.0, 1e-6));
    // Half a cycle: the other peak, the other way.
    swing.run_time = kCycleSeconds / 2.0;
    CHECK(near(degrees(leg_angle(swing)), -kLegSwingDegrees, 1e-4));
    CHECK(near(degrees(arm_angle(swing)), -kArmSwingDegrees, 1e-4));
    // A body that is not walking has no angle at all, whenever its clock happens to be.
    Swing still;
    still.run_time = 0.13;
    CHECK(near(leg_angle(still), 0.0));
    CHECK(near(arm_angle(still), 0.0));
}

TEST_CASE("a limb turns about its own joint, so the joint itself does not move") {
    // A leg hanging from a hip at y 1.0, its foot 1.0 below: a quarter turn puts the foot the same
    // distance forward and no further down.
    const auto hip = turn_about_x(1.0f, 0.0f, 1.0f, 0.0f, 0.0);
    CHECK(near(hip.y, 1.0, 1e-5));
    CHECK(near(hip.z, 0.0, 1e-5));
    const double quarter = 3.14159265358979323846 / 2.0;
    const auto foot = turn_about_x(0.0f, 0.0f, 1.0f, 0.0f, quarter);
    CHECK(near(foot.y, 1.0, 1e-5));
    CHECK(near(foot.z, -1.0, 1e-5));
    // Turning back the other way sends it forward instead: the swing has two sides.
    const auto other = turn_about_x(0.0f, 0.0f, 1.0f, 0.0f, -quarter);
    CHECK(near(other.z, 1.0, 1e-5));
}
