// A mob in water: the stroke every tick, the heading kept while there is one, and the float when
// there is not. These are the rules core/mob_swim.hpp's `decide` answers for the walker's wet
// ticks.

#include "doctest.h"

#include "core/mob_swim.hpp"

#include <cmath>

using VoxelEngine::mob_swim::decide;
using VoxelEngine::mob_swim::Query;

namespace {

bool near(float a, float b) { return std::fabs(a - b) < 1e-5f; }

} // namespace

TEST_CASE("a dry body does nothing, and a wet one strokes every tick") {
    Query dry;
    CHECK_FALSE(decide(dry).stroke);
    Query wet;
    wet.in_liquid = true;
    CHECK(decide(wet).stroke);
    CHECK(decide(wet).reset_walk_clocks);
    // A body standing in a one-deep pond is on the ground and still strokes; the walking clocks
    // are the only thing the ground changes.
    Query shallow;
    shallow.in_liquid = true;
    shallow.on_ground = true;
    CHECK(decide(shallow).stroke);
    CHECK_FALSE(decide(shallow).reset_walk_clocks);
}

TEST_CASE("the heading is kept while one exists, and the body floats without it") {
    Query routed;
    routed.in_liquid = true;
    routed.has_route = true;
    routed.wish_x = 3.0f;
    routed.wish_z = 4.0f;
    const auto steered = decide(routed);
    CHECK(steered.steer);
    CHECK(near(steered.aim_x, 0.6f));
    CHECK(near(steered.aim_z, 0.8f));

    Query still;
    still.in_liquid = true;
    const auto floating = decide(still);
    CHECK(floating.stroke);
    CHECK_FALSE(floating.steer);
    // Nothing to steer at is the float-in-place answer, not a swim into a wall.
    CHECK(near(floating.aim_x, 0.0f));
    CHECK(near(floating.aim_z, 0.0f));
}

TEST_CASE("the shore numbers are the game's own") {
    CHECK(VoxelEngine::mob_swim::kShoreReach == 12);
    CHECK(VoxelEngine::mob_swim::kShoreRescanTicks == 20);
}
