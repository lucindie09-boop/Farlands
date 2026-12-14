// The body-yaw rule, pinned against the game's own numbers.
//
// The rule is the one `player_controller_input.cpp` runs: while moving the body eases
// 0.3 of the way to the travel direction per 20 Hz tick, it holds when still, and the
// look may lead it by at most 35 degrees. The tests pin the per-tick ease, the clamp,
// the hold, and that a frame's delta does not change the result.

#include "doctest.h"

#include "engine/body_yaw.hpp"

using namespace VoxelEngine;

namespace {

constexpr float kPi = 3.14159265358979f;

} // namespace

TEST_CASE("body yaw: the constants are the game's") {
    CHECK(kBodyTurnPerTick == doctest::Approx(0.3f));
    CHECK(kBodyMaxYaw == doctest::Approx(35.0f * kPi / 180.0f));
}

TEST_CASE("body yaw: one tick eases 0.3 of the gap toward the travel direction") {
    // +X travel is -pi/2 in the engine's convention.
    const farlands::Vec3 wish{1.0f, 0.0f, 0.0f};
    const float yaw = step_body_yaw(0.0f, 0.0f, wish, 1.0f / 20.0f);
    CHECK(yaw == doctest::Approx(-0.3f * kPi / 2.0f));
}

TEST_CASE("body yaw: the ease is per 20 Hz tick, so a frame rate does not change it") {
    const farlands::Vec3 wish{0.0f, 0.0f, -1.0f};
    float slow = 0.0f;
    for (int i = 0; i < 10; ++i) slow = step_body_yaw(slow, 0.0f, wish, 1.0f / 10.0f);
    float fast = 0.0f;
    for (int i = 0; i < 40; ++i) fast = step_body_yaw(fast, 0.0f, wish, 1.0f / 40.0f);
    CHECK(slow == doctest::Approx(fast).epsilon(0.0001));
}

TEST_CASE("body yaw: standing still holds the body") {
    CHECK(step_body_yaw(0.4f, 0.4f, farlands::Vec3{}, 1.0f / 20.0f) ==
          doctest::Approx(0.4f));
}

TEST_CASE("body yaw: the look may lead the body by at most 35 degrees") {
    // The look turns hard left; the body is dragged to look - max.
    const float yaw = step_body_yaw(0.0f, 1.0f, farlands::Vec3{}, 1.0f / 20.0f);
    CHECK(yaw == doctest::Approx(1.0f - kBodyMaxYaw));
    const float other = step_body_yaw(0.0f, -1.0f, farlands::Vec3{}, 1.0f / 20.0f);
    CHECK(other == doctest::Approx(-1.0f + kBodyMaxYaw));
}

TEST_CASE("body yaw: a turn through the seam takes the short way") {
    // Just under +pi turning to 0 is a short step down through 0, not a whole spin up
    // through -pi. The look is the body's own, so the clamp cannot answer this one.
    const float start = kPi - 0.05f;
    const farlands::Vec3 wish{0.0f, 0.0f, -1.0f};
    const float yaw = step_body_yaw(start, start, wish, 1.0f / 20.0f);
    CHECK(yaw < start);
    CHECK(yaw > start - 1.0f);
}
