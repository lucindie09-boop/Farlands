// The rules a dropped pile follows after it lands: merging, the collect flight and the fade.
// The expected numbers are the rule's own constants read back, not recorded from a run.

#include "doctest.h"

#include "core/item_drop_life.hpp"

#include <cmath>

using VoxelEngine::item_body::Flight;
using VoxelEngine::item_body::Pile;

namespace {

bool near(double a, double b) { return std::fabs(a - b) < 1e-4; }

Pile pile(int32_t block, int32_t count, float x, float z, double age = 0.0) {
    Pile p;
    p.block_id = block;
    p.count = count;
    p.position = farlands::Vec3{x, 10.0f, z};
    p.half = farlands::Vec3{0.25f, 0.25f, 0.25f};
    p.age = age;
    return p;
}

} // namespace

TEST_CASE("two heaps of one kind merge where they nearly touch, and only then") {
    // Two boxes 0.25 each way: centres half a block apart is touching, and still within the
    // sideways gap.
    CHECK(VoxelEngine::item_body::can_merge(pile(1, 1, 0.0f, 0.0f), pile(1, 1, 0.5f, 0.0f)));
    // A whole block apart leaves 0.5 of air: the tolerance itself, so it still merges.
    CHECK(VoxelEngine::item_body::can_merge(pile(1, 1, 0.0f, 0.0f), pile(1, 1, 1.0f, 0.0f)));
    // A block and a half leaves a block of air, which is a second heap.
    CHECK_FALSE(VoxelEngine::item_body::can_merge(pile(1, 1, 0.0f, 0.0f), pile(1, 1, 1.75f, 0.0f)));
    // One kind only, and a stack cap that the sum must fit inside.
    CHECK_FALSE(VoxelEngine::item_body::can_merge(pile(1, 1, 0.0f, 0.0f), pile(2, 1, 0.0f, 0.0f)));
    CHECK_FALSE(VoxelEngine::item_body::can_merge(pile(1, 40, 0.0f, 0.0f), pile(1, 40, 0.0f, 0.0f)));
    CHECK(VoxelEngine::item_body::can_merge(pile(1, 32, 0.0f, 0.0f), pile(1, 32, 0.0f, 0.0f)));
}

TEST_CASE("the fuller pile takes the other on, and a tie goes to the older one") {
    CHECK(VoxelEngine::item_body::is_more(pile(1, 8, 0.0f, 0.0f), pile(1, 2, 0.0f, 0.0f)));
    CHECK_FALSE(VoxelEngine::item_body::is_more(pile(1, 2, 0.0f, 0.0f), pile(1, 8, 0.0f, 0.0f)));
    // Equal counts: the pile that has been in the world longer stays. A full tie answers
    // false, so the caller compares and never swaps.
    CHECK(VoxelEngine::item_body::is_more(pile(1, 4, 0.0f, 0.0f, 5.0), pile(1, 4, 0.0f, 0.0f, 1.0)));
    CHECK_FALSE(VoxelEngine::item_body::is_more(pile(1, 4, 0.0f, 0.0f, 1.0), pile(1, 4, 0.0f, 0.0f, 1.0)));
}

TEST_CASE("a merge keeps the younger clock and the motion that was actually moving") {
    const Pile old_pile = pile(1, 4, 0.0f, 0.0f, 9.0);
    const Pile fresh = pile(1, 2, 0.0f, 0.0f, 1.0);
    CHECK(near(VoxelEngine::item_body::merged_age(old_pile, fresh), 1.0));

    // The survivor is still; the joining one moves. The merged pile carries on moving: a
    // pile on the ground must not pull a moving stack to a stop.
    Pile still = pile(1, 8, 0.0f, 0.0f);
    Pile moving = pile(1, 2, 0.0f, 0.0f);
    moving.velocity = farlands::Vec3{3.0f, 0.0f, 0.0f};
    moving.spin = farlands::Vec3{0.0f, 2.0f, 0.0f};
    const auto carried = VoxelEngine::item_body::merge_motion(still, moving);
    CHECK(near(carried.velocity.x, 3.0));
    CHECK(near(carried.spin.y, 2.0));

    // Both moving: the momenta add, weighted by count. 8 at 2 and 2 at 7 is 3 a second.
    Pile fast = pile(1, 2, 0.0f, 0.0f);
    fast.velocity = farlands::Vec3{7.0f, 0.0f, 0.0f};
    Pile heavy = pile(1, 8, 0.0f, 0.0f);
    heavy.velocity = farlands::Vec3{2.0f, 0.0f, 0.0f};
    const auto blended = VoxelEngine::item_body::merge_motion(heavy, fast);
    CHECK(near(blended.velocity.x, 3.0));
}

TEST_CASE("the collect flight leaves the ground, lifts, and arrives at the chest") {
    Flight flight;
    flight.from = farlands::Vec3{0.0f, 0.0f, 0.0f};
    flight.to = VoxelEngine::item_body::collect_target(farlands::Vec3{1.0f, 0.0f, 0.0f});
    CHECK(near(flight.to.x, 1.0));
    CHECK(near(flight.to.y, VoxelEngine::item_body::kCollectHeight));

    // At the start it is where the pile lay; at the end it is at the chest.
    const farlands::Vec3 start = VoxelEngine::item_body::flight_position(flight, 0.0f);
    CHECK(near(start.x, 0.0));
    CHECK(near(start.y, 0.0));
    const farlands::Vec3 end = VoxelEngine::item_body::flight_position(flight, 1.0f);
    CHECK(near(end.x, 1.0));
    CHECK(near(end.y, VoxelEngine::item_body::kCollectHeight));
    // In between it is above the straight line: the control point is lifted.
    const farlands::Vec3 middle = VoxelEngine::item_body::flight_position(flight, 0.5f);
    CHECK(middle.y > 0.5f * VoxelEngine::item_body::kCollectHeight);

    // The drawn size shrinks to `kCollectShrink` by the arrival.
    flight.scale = 0.5f;
    CHECK(near(VoxelEngine::item_body::flight_scale(flight, 0.0f), 0.5));
    CHECK(near(VoxelEngine::item_body::flight_scale(flight, 1.0f),
               0.5 * VoxelEngine::item_body::kCollectShrink));

    // The clock steps by the flight's own duration, and never past 1.
    CHECK(near(VoxelEngine::item_body::flight_progress(flight, 0.08f), 0.5));
    CHECK(near(VoxelEngine::item_body::flight_progress(flight, 5.0f), 1.0));
}

TEST_CASE("a pile fades over its last eight seconds and is removed at five minutes") {
    CHECK(near(VoxelEngine::item_body::fade_of(0.0), 1.0));
    CHECK(near(VoxelEngine::item_body::fade_of(291.0), 1.0));
    // Halfway through the fade: four of the eight seconds left.
    CHECK(near(VoxelEngine::item_body::fade_of(296.0), 0.5));
    CHECK(near(VoxelEngine::item_body::fade_of(300.0), 0.0));
    CHECK_FALSE(VoxelEngine::item_body::expired(299.9));
    CHECK(VoxelEngine::item_body::expired(300.0));
}
