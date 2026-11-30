#include "doctest.h"
#include "nav_test_world.hpp"
#include "pathfinding/pathfinder.hpp"

#include <algorithm>

using namespace VoxelEngine::nav;
namespace nt = navtest;

// A body is not a player's height, and the planner has to plan for the body it was asked about:
// a goblin's box is 1.4375 (`data/mobs.json` "height", its model's own top) where the player's is
// 1.8, and the difference
// is a slabbed corridor -- 1.5 of headroom -- that one walks down and the other cannot enter.

TEST_CASE("A goblin walks under a slabbed roof that a player's box does not fit below") {
    // A slab ceiling: the block's own collision is the top half of its cell, so a 10-high floor
    // leaves 1.5 of headroom. A 1.4375 body (a goblin, data/mobs.json "height") walks it, a block
    // of a pixel over its head; a 1.8 one
    // (the player's box, NavCosts' default) does not fit and cannot climb onto the slab, which
    // is 1.5 up against a 1.0 max rise.
    nt::World w;
    w.default_ground = 10;
    for (int32_t x = 5; x <= 15; ++x) {
        for (int32_t z = -48; z <= 48; ++z) {
            w.set_cell(x, 11, z, CellClass::Partial, 0.5f, 1.0f);
        }
    }

    NavQuery q;
    q.start = NavNode{0, 10, 0};
    q.goal = NavNode{20, 10, 0};

    NavView tall_view = nt::make_view(w, 48);
    const NavCosts tall;
    Pathfinder tall_finder(tall_view, tall);
    CHECK_FALSE(tall_finder.search(q).found);

    NavCosts short_body;
    short_body.body_height = 1.4375f;
    NavView short_view = nt::make_view(w, 48, short_body);
    Pathfinder short_finder(short_view, short_body);
    const NavPath path = short_finder.search(q);
    CHECK(path.found);
    const bool under_the_roof = std::any_of(path.nodes.begin(), path.nodes.end(),
        [](const NavNode& n) { return n.x >= 5 && n.x <= 15 && n.y == 10; });
    CHECK(under_the_roof);
}
