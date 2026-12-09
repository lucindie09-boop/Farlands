// The pace rule: a mob's data speed into the sim's multiplier, and the four states' shares.
// Expected numbers are the rule's own constants multiplied out, not recorded from a run.

#include "doctest.h"

#include "core/mob_pace.hpp"

#include <cmath>

using VoxelEngine::mob_pace::move_speed;
using VoxelEngine::mob_pace::speed_multiplier;
using VoxelEngine::mob_pace::speed_state_multiplier;

namespace {

bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }

} // namespace

TEST_CASE("a goblin's data speed becomes blocks a second and a share of the player's walk") {
    // data/mobs.json says 0.30. 0.30 * 9.52 = 2.856 blocks a second.
    CHECK(near(move_speed(0.30, ""), 2.856));
    // 2.856 / 4.317 = 0.6616 of the player's own walk -- a goblin is slower than a player.
    CHECK(near(speed_multiplier(0.30, ""), 2.856 / 4.317));
    CHECK(speed_multiplier(0.30, "") < 1.0);
    // A body with the player's own speed value would walk at exactly the player's pace:
    // 4.317 / 9.52 = 0.4534.
    CHECK(near(speed_multiplier(4.317 / 9.52, ""), 1.0));
}

TEST_CASE("the four states scale the pace, and a state the table does not name does not") {
    CHECK(near(speed_state_multiplier("idle"), 0.6));
    CHECK(near(speed_state_multiplier("chasing"), 1.0));
    CHECK(near(speed_state_multiplier("loot"), 1.1));
    CHECK(near(speed_state_multiplier("fleeing"), 1.3));
    // An unnamed state walks at the mob's own pace, not at zero: a new state is not a stopped body.
    CHECK(near(speed_state_multiplier("grazing"), 1.0));
    CHECK(near(speed_state_multiplier(""), 1.0));

    // A goblin strolling is 0.6 of its own pace, so 1.7136 blocks a second.
    CHECK(near(move_speed(0.30, "idle"), 2.856 * 0.6));
    CHECK(near(move_speed(0.30, "fleeing"), 2.856 * 1.3));
    // Fleeing is faster than chasing, which is faster than a stroll.
    CHECK(move_speed(0.30, "fleeing") > move_speed(0.30, "chasing"));
    CHECK(move_speed(0.30, "chasing") > move_speed(0.30, "idle"));
}
