#include "doctest.h"

#include "core/mob_loot.hpp"

using VoxelEngine::mob_loot::Decision;
using VoxelEngine::mob_loot::decide;
using VoxelEngine::mob_loot::in_reach;

TEST_CASE("mob loot: the reach is the game's two bounds") {
    CHECK(in_reach(0.0, 0.0));
    CHECK(in_reach(1.3, 0.0));
    CHECK_FALSE(in_reach(1.31, 0.0));
    CHECK(in_reach(0.5, -1.2));
    CHECK_FALSE(in_reach(0.5, 1.21));
}

TEST_CASE("mob loot: a tool is kept, a plain item is thrown back") {
    CHECK(decide(true, false, false) == Decision::kKeep);
    CHECK(decide(false, false, false) == Decision::kThrowBack);
}

TEST_CASE("mob loot: a torch goes to a free offhand and stays in the hand when it is taken") {
    CHECK(decide(true, true, true) == Decision::kKeepTorchOffhand);
    CHECK(decide(true, true, false) == Decision::kKeep);
}
