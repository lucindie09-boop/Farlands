// The walk-swing blend, pinned against the game's own numbers.
//
// The rule is the one `player_model_pose.cpp` runs: a target from the speed, a per-tick
// ease toward it, a floor at zero. The test pins the shape (a body at rest stays at rest, a
// body at full speed arrives in about a second, the blend never overshoots) and the one
// number that is easy to get wrong: the ease is per 20 Hz tick, not per frame, so the same
// delta gives the same blend at any frame rate.

#include "doctest.h"

#include "render/walk_swing.hpp"

using namespace VoxelEngine;

namespace {

// One second at 60 frames, which is how the game's own clock runs it.
double run(double swing, double speed, double seconds) {
    for (int i = 0; i < 60; ++i) {
        swing = step_walk_swing(swing, speed, seconds / 60.0);
    }
    return swing;
}

} // namespace

TEST_CASE("walk swing: the constants are the game's") {
    CHECK(kWalkTickRate == doctest::Approx(20.0));
    CHECK(kWalkFullSwingSpeed == doctest::Approx(5.0));
    CHECK(kWalkSwingEase == doctest::Approx(0.4));
    CHECK(kWalkCycleSeconds == doctest::Approx(0.4716));
}

TEST_CASE("walk swing: a body at rest stays at rest and a moving body reaches full") {
    CHECK(step_walk_swing(0.0, 0.0, 1.0 / 60.0) == 0.0);
    // Standing still from a walk: one second is enough to land on the floor and snap to 0.
    CHECK(run(1.0, 0.0, 1.0) == 0.0);
    // Full speed from nothing: near full after one second, never above it.
    const double arrived = run(0.0, 5.0, 1.0);
    CHECK(arrived > 0.99);
    CHECK(arrived <= 1.0);
}

TEST_CASE("walk swing: half speed settles at half the blend") {
    double swing = 0.0;
    for (int i = 0; i < 600; ++i) {
        swing = step_walk_swing(swing, 2.5, 1.0 / 60.0);
    }
    CHECK(swing == doctest::Approx(0.5).epsilon(0.01));
}

TEST_CASE("walk swing: the floor snaps a nearly-stopped blend to zero") {
    // Below the floor, one step at rest is zero: no body twitches forever.
    CHECK(step_walk_swing(kWalkSwingFloor * 0.5, 0.0, 1.0 / 60.0) == 0.0);
    // And a blend above the floor moves down, not to zero in one step.
    const double next = step_walk_swing(0.5, 0.0, 1.0 / 60.0);
    CHECK(next > 0.0);
    CHECK(next < 0.5);
}

TEST_CASE("walk swing: the ease is per 20 Hz tick, so a frame rate does not change it") {
    // The same elapsed time at 30 and at 120 frames must land on the same blend, because
    // the exponent is `delta * kTickRate`, not `delta`.
    double slow = 0.0;
    for (int i = 0; i < 30; ++i) slow = step_walk_swing(slow, 5.0, 1.0 / 30.0);
    double fast = 0.0;
    for (int i = 0; i < 120; ++i) fast = step_walk_swing(fast, 5.0, 1.0 / 120.0);
    CHECK(slow == doctest::Approx(fast).epsilon(0.0001));
}

TEST_CASE("walk swing: the rate is the blend, and zero when the body stands") {
    CHECK(walk_swing_rate(0.0) == 0.0);
    CHECK(walk_swing_rate(1.0) == doctest::Approx(1.0));
    CHECK(walk_swing_rate(0.5) == doctest::Approx(0.5));
}

TEST_CASE("walk swing: the phase advances by the rate and wraps in [0,1)") {
    CHECK(walk_phase(0.0, 1.0, 0.0) == 0.0);
    CHECK(walk_phase(0.0, 1.0, 0.25) == doctest::Approx(0.25));
    CHECK(walk_phase(0.9, 1.0, 0.2) == doctest::Approx(0.1).epsilon(0.0001));
    CHECK(walk_phase(0.5, 0.0, 1.0) == doctest::Approx(0.5));
    // A whole number of turns lands back at the start, not at 1.0.
    CHECK(walk_phase(0.0, 1.0, 1.0) == doctest::Approx(0.0));
    for (int i = 0; i < 100; ++i) {
        const double phase = walk_phase(0.0, 1.0, static_cast<double>(i) * 0.37);
        CHECK(phase >= 0.0);
        CHECK(phase < 1.0);
    }
}
