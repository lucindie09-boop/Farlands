#include "doctest.h"

#include "core/mob_equipment.hpp"

#include <random>

using VoxelEngine::mob_equipment::carries;
using VoxelEngine::mob_equipment::roll;

TEST_CASE("mob equipment: the chance is the open end of the interval") {
    CHECK_FALSE(carries(0.25, 0.25));
    CHECK(carries(0.25, 0.2499));
    CHECK(carries(0.25, 0.0));
    CHECK_FALSE(carries(0.0, 0.0));
    CHECK_FALSE(carries(0.25, -0.1));
}

TEST_CASE("mob equipment: an unknown id is an empty hand") {
    const auto kit = roll(0, 0.9, 0.5);
    CHECK(kit.offhand == 0);
}

TEST_CASE("mob equipment: the roll decides the offhand, not the item") {
    CHECK(roll(42, 0.25, 0.10).offhand == 42);
    CHECK(roll(42, 0.25, 0.30).offhand == 0);
}

TEST_CASE("mob equipment: a seeded run carries at the entry's rate, within a wide band") {
    std::mt19937 rng(0x5EED1234u);
    std::uniform_real_distribution<double> dice(0.0, 1.0);
    int32_t carried = 0;
    for (int32_t i = 0; i < 4000; ++i) {
        if (roll(7, 0.25, dice(rng)).offhand == 7) ++carried;
    }
    // 0.25 of 4000 is 1000; a band of 900..1100 is wide enough that a correct rule cannot miss it.
    CHECK(carried > 900);
    CHECK(carried < 1100);
}
