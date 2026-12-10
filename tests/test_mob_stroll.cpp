// The idle stroll's decision and its goal: the game's 1-in-120 per tick, its 2-to-6 block reach
// and its 4 blocks of rise. Expected numbers are the game's own constants, not a recorded run.

#include "doctest.h"

#include "core/mob_stroll.hpp"

#include <cmath>

using VoxelEngine::mob_stroll::due;
using VoxelEngine::mob_stroll::pick;
using VoxelEngine::mob_stroll::Query;

namespace {

bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

Query ready() {
    Query query;
    query.wander = true;
    query.on_ground = true;
    query.idle_ticks = 0;
    query.ticks = 1;
    query.roll = 0.0;
    return query;
}

} // namespace

TEST_CASE("a stroll is due only from a body that is idle, grounded and free") {
    CHECK(due(ready()));
    // The chance is 1 in 120 a tick: 0.008 is under it, 0.0084 is over.
    Query over = ready();
    over.roll = 0.0084;
    CHECK_FALSE(due(over));
    Query under = ready();
    under.roll = 0.008;
    CHECK(due(under));

    Query wander = ready();
    wander.wander = false;
    CHECK_FALSE(due(wander));
    Query target = ready();
    target.has_target = true;
    CHECK_FALSE(due(target));
    Query route = ready();
    route.has_route = true;
    CHECK_FALSE(due(route));
    Query air = ready();
    air.on_ground = false;
    CHECK_FALSE(due(air));
    Query resting = ready();
    resting.idle_ticks = 1;
    CHECK_FALSE(due(resting));
}

TEST_CASE("the chance scales with the ticks a decision covers, and stops at one") {
    Query four = ready();
    four.ticks = 4;
    four.roll = 0.03;  // 4 * 1/120 = 0.0333
    CHECK(due(four));
    Query far = ready();
    far.ticks = 240;  // 2 a second: the chance is capped at certainty
    far.roll = 0.99;
    CHECK(due(far));
    Query none = ready();
    none.ticks = 0;
    CHECK_FALSE(due(none));
    Query negative = ready();
    negative.roll = -0.1;
    CHECK_FALSE(due(negative));
}

TEST_CASE("the goal lands at the bearing and inside the game's 2-to-6 block reach") {
    // East is +x; the bearing is measured from +x toward -z (the yaw the sim's own atan2 uses).
    const auto east = pick(10.0, 20.0, 0.0, 4.0);
    CHECK(near(east.x, 14.0));
    CHECK(near(east.z, 20.0));
    CHECK(near(east.rise, 4.0));
    // A reach under the minimum and over the maximum is clamped, not obeyed.
    const auto short_reach = pick(0.0, 0.0, 0.0, 0.5);
    CHECK(near(short_reach.x, 2.0));
    const auto long_reach = pick(0.0, 0.0, 0.0, 40.0);
    CHECK(near(long_reach.x, 6.0));
    // A quarter turn goes 6 blocks toward -z.
    const auto north = pick(0.0, 0.0, 1.5707963267948966, 6.0);
    CHECK(near(north.x, 0.0));
    CHECK(near(north.z, -6.0));
}
