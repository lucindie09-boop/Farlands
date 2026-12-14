// The player body's baked blend, pinned against the clip numbers the bake reports.
//
// `render/player_animations.hpp` is generated from Run.anim and Idle.anim; this test reads it
// through `render/player_animation.hpp` and checks the four rules the game's tree has: rest
// plus the run at the walk amount, the idle added over it, the holding arm's half run, and the
// run's phase advancing through one 0.4716 s cycle every 0.4716 s at full speed.

#include "doctest.h"

#include "render/player_animation.hpp"

#include <algorithm>
#include <cmath>

using namespace VoxelEngine::player_anim;

namespace {

double angle_of(const Quat& q) { return 2.0 * std::acos(std::fabs(q.w) > 1.0 ? 1.0 : std::fabs(q.w)); }

double peak_of(int part, double swing, bool half) {
    double peak = 0.0;
    for (int step = 0; step < kSamples; ++step) {
        const double phase = static_cast<double>(step) / static_cast<double>(kSamples);
        peak = std::max(peak, angle_of(part_pose(part, swing, phase, 0.0, half)));
    }
    return peak;
}

} // namespace

TEST_CASE("player animation: the generated table is the player model's shape") {
    CHECK(kSamples == 32);
    CHECK(kPartCount == 6);
    CHECK(kRunLength == doctest::Approx(1.0f));
    CHECK(kIdleLength == doctest::Approx(4.208333f).epsilon(0.0001));
}

TEST_CASE("player animation: a standing body is rest plus the idle, not a rest pose") {
    // Legs have no idle track: the idle layer must leave them alone.
    const Quat left_leg = part_pose(0, 0.0, 0.0, 0.0);
    CHECK(left_leg.w == doctest::Approx(1.0).epsilon(0.0001));
    // The arms do carry the hang, so the idle delta is not the identity.
    const Quat arm = part_pose(4, 0.0, 0.0, 0.0);
    CHECK(angle_of(arm) > 0.001);
    CHECK(std::fabs(arm.w) < 0.999999);
}

TEST_CASE("player animation: full swing turns a leg the game's 80 degrees") {
    const double leg = peak_of(0, 1.0, false);
    CHECK(leg == doctest::Approx(1.4).epsilon(0.02));
    const double arm = peak_of(3, 1.0, false);
    CHECK(arm == doctest::Approx(1.0).epsilon(0.02));
}

TEST_CASE("player animation: a half swing turns the leg half as far") {
    const double full = peak_of(0, 1.0, false);
    const double half = peak_of(0, 0.5, false);
    // The idle layer adds a couple of degrees, so this is a ratio with a tolerance rather than
    // an equality; the walk half of it is exactly half.
    CHECK(half > 0.45 * full);
    CHECK(half < 0.55 * full);
}

TEST_CASE("player animation: a filling hand halves the run of its own arm") {
    const double full = peak_of(4, 1.0, false);
    const double held = peak_of(4, 1.0, true);
    CHECK(held > 0.45 * full);
    CHECK(held < 0.60 * full);
}

TEST_CASE("player animation: the phase advances one cycle every 0.4716 s at full swing") {
    CHECK(advance_run_phase(0.0, 1.0, kCycleSeconds) ==
          doctest::Approx(0.0).epsilon(0.0001));
    CHECK(advance_run_phase(0.0, 1.0, kCycleSeconds * 0.25) ==
          doctest::Approx(0.25).epsilon(0.0001));
    CHECK(advance_run_phase(0.0, 0.5, kCycleSeconds * 0.25) ==
          doctest::Approx(0.125).epsilon(0.0001));
    CHECK(advance_run_phase(0.0, 1.0, 0.0) == doctest::Approx(0.0));
}
