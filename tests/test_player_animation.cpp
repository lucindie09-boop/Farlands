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
#include <utility>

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
// The turn about one of the rig's own axes, with its sign: 2 atan2 of that component. A walk
// sample is one hinge (the idle's roll is a twentieth of it), so this is its swing and its way.
double turn_about(const Quat& q, int axis) {
    const double component = axis == 0 ? q.x : (axis == 1 ? q.y : q.z);
    return 2.0 * std::atan2(component, q.w);
}

// A part's swing at every phase of the run, at a full walk.
void swings_of(int part, double* low, double* high) {
    *low = 0.0;
    *high = 0.0;
    for (int step = 0; step < kSamples; ++step) {
        const double phase = static_cast<double>(step) / static_cast<double>(kSamples);
        const double turn = turn_about(part_pose(part, 1.0, phase, 0.0, false), 0);
        *low = std::min(*low, turn);
        *high = std::max(*high, turn);
    }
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

TEST_CASE("player animation: a leg swings BOTH ways from the rest pose") {
    // The bake fits each track to one harmonic about its own hinge. An axis picked while the keys
    // were still being read signed the first half of the cycle the wrong way, and the leg then
    // swung from -13.5 degrees to 80 instead of -80 to 80: one direction only.
    for (const int part : {0, 1}) {
        double low = 0.0;
        double high = 0.0;
        swings_of(part, &low, &high);
        CHECK(low < -1.35);
        CHECK(high > 1.35);
        // The same distance each way, which is what a hinge about a fixed axis does.
        CHECK(std::fabs(high + low) < 0.05);
    }
}

TEST_CASE("player animation: an arm swings against the leg on its own side") {
    // The run pairs a limb with its own diagonal: the arm's track and the leg's are opposed, so
    // the two parts of one side must read opposite turns at every phase. The clip's un-suffixed
    // `arm`/`leg` are that pair, and they are the file's node 3 and node 0.
    for (const auto pair : {std::pair<int, int>{0, 3}, std::pair<int, int>{1, 4}}) {
        for (int step = 0; step < kSamples; ++step) {
            const double phase = static_cast<double>(step) / static_cast<double>(kSamples);
            const double leg = turn_about(part_pose(pair.first, 1.0, phase, 0.0, false), 0);
            const double arm = turn_about(part_pose(pair.second, 1.0, phase, 0.0, false), 0);
            CHECK(leg * arm <= 0.0);
        }
    }
}

TEST_CASE("player animation: the standing arms are mirrored about the body's roll axis") {
    // The idle's two tracks are one hang, mirrored between the arms: the same 0 to 3.4 degrees
    // about the body's own Z, with opposite signs. One sign for both is one arm into the body.
    double biggest = 0.0;
    for (int step = 0; step < kSamples; ++step) {
        const double phase = static_cast<double>(step) / static_cast<double>(kSamples);
        const double left = turn_about(part_pose(3, 0.0, 0.0, phase, false), 2);
        const double right = turn_about(part_pose(4, 0.0, 0.0, phase, false), 2);
        biggest = std::max(biggest, std::fabs(left));
        // The two arms carry the same hang, mirrored: apart from the phase where it crosses
        // zero, one is always turning the opposite way from the other.
        if (std::fabs(left) > 1e-4 && std::fabs(right) > 1e-4) {
            CHECK(left * right < 0.0);
        }
    }
    // The hang's own 3.4 degrees, so a table that lost the idle's arms fails here too.
    CHECK(biggest > 0.05);
    CHECK(biggest < 0.07);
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
