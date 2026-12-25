// The dropped item's body rule: the numbers pinned, because the game and V1 both solve
// against them now and a silent change would move a body in one renderer only.
//
// The expected values were worked out from the rule itself (half a cell, a quarter
// more per doubling, three surface points an axis), not recorded from a run: the rule
// is the thing being checked.
//
// `CHECK` by convention: exceptions are on in this build, so `REQUIRE` compiles, but the
// suite's ordinary assertions are `CHECK`/`CHECK_FALSE` (docs/testing.md).

#include "doctest.h"

#include "core/item_body_shape.hpp"

#include <cmath>
#include <vector>

using VoxelEngine::item_body::Box;
using VoxelEngine::item_body::Shape;

namespace {

Box unit_cell() { return Box{{0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}}; }

bool near(double a, double b) { return std::fabs(a - b) < 1e-4; }

} // namespace

TEST_CASE("a single dropped block is half a cell, centred on it") {
    const Shape body =
        VoxelEngine::item_body::build({unit_cell()}, VoxelEngine::item_body::body_scale(1));
    CHECK(body.boxes.size() == 1);
    if (body.boxes.size() == 1) {
        // The box, scaled about the centre of the cell: 0.25 to 0.75 on every axis.
        CHECK(near(body.boxes[0].lo.x, 0.25));
        CHECK(near(body.boxes[0].hi.x, 0.75));
    }
    CHECK(near(body.centre.x, 0.5));
    CHECK(near(body.centre.y, 0.5));
    CHECK(near(body.centre.z, 0.5));
    CHECK(near(body.size.x, 0.5));
    CHECK(near(body.half.x, 0.25));
    // One box at the origin, a quarter of a cell each way: the reach is its diagonal.
    CHECK(near(body.offsets[0].x, 0.0));
    CHECK(near(body.halves[0].y, 0.25));
    CHECK(near(body.reach, std::sqrt(3.0) * 0.25));
    // Unit mass, cube of half extent 0.25: m * (h^2 + h^2) / 3 / m.
    CHECK(near(body.inertia.x, 0.125 * (0.0625 + 0.0625) / 3.0 / 0.125));
    // A cube's shell at three points an axis: 27 samples less the one inside.
    CHECK(body.points.size() == 26);
}

TEST_CASE("a pile grows by a quarter a doubling and stops at twice the base") {
    CHECK(near(VoxelEngine::item_body::merge_scale(1), 1.0));
    CHECK(near(VoxelEngine::item_body::merge_scale(2), 1.25));
    CHECK(near(VoxelEngine::item_body::merge_scale(8), 1.75));
    // Six doublings would be 2.5, so the cap holds it at 2.
    CHECK(near(VoxelEngine::item_body::merge_scale(64), 2.0));
    CHECK(near(VoxelEngine::item_body::body_scale(1), 0.5));
    CHECK(near(VoxelEngine::item_body::body_scale(64), 1.0));
    // Eight is 0.875 of a cell: the same body, drawn and solved bigger.
    const Shape pile =
        VoxelEngine::item_body::build({unit_cell()}, VoxelEngine::item_body::body_scale(8));
    CHECK(near(pile.size.x, 0.875));
    CHECK(near(pile.half.x, 0.4375));
    // Inertia goes with the SIZE squared -- for a cube it is 2h^2/3 -- so a bigger pile
    // turns more slowly at the same spin, which is the point of solving it as one body.
    CHECK(near(pile.inertia.x, 2.0 * 0.4375 * 0.4375 / 3.0));
    CHECK(pile.inertia.x > 0.0416667);
}

TEST_CASE("a two-box shape keeps both boxes, their own offsets and twice the points") {
    const std::vector<Box> stairs{Box{{0.0f, 0.0f, 0.0f}, {1.0f, 0.5f, 1.0f}},
                                  Box{{0.0f, 0.5f, 0.0f}, {1.0f, 1.0f, 1.0f}}};
    const Shape body = VoxelEngine::item_body::build(stairs, VoxelEngine::item_body::body_scale(1));
    CHECK(body.boxes.size() == 2);
    // Half a cell tall overall, and each box half of that: centred on the cell.
    CHECK(near(body.size.y, 0.5));
    CHECK(near(body.offsets[0].y, -0.125));
    CHECK(near(body.offsets[1].y, 0.125));
    CHECK(body.points.size() == 52);
}

TEST_CASE("a pile is reached from the game's own distance, and not before its delay") {
    const farlands::Vec3 at{0.0f, 10.0f, 0.0f};
    const farlands::Vec3 feet{0.0f, 10.0f, 0.0f};
    // Under the feet, but a pile is not taken in the first six tenths of a second: that is
    // the time a throw has to leave the hand it came from.
    CHECK_FALSE(VoxelEngine::item_body::within_pickup(at, 0.2, feet));
    // Just after it, not on it: the delay is a float constant and the age a double, so the
    // instant itself is a rounding question and not a rule.
    CHECK_FALSE(VoxelEngine::item_body::within_pickup(at, 0.59, feet));
    CHECK(VoxelEngine::item_body::within_pickup(at, 0.61, feet));
    // Sideways it is the radius; vertically it is the radius plus one, so a pile on a ledge
    // above is not collected from the floor.
    CHECK(VoxelEngine::item_body::within_pickup(farlands::Vec3{1.1f, 12.0f, 0.0f}, 1.0, feet));
    CHECK_FALSE(VoxelEngine::item_body::within_pickup(farlands::Vec3{1.3f, 10.0f, 0.0f}, 1.0, feet));
    CHECK_FALSE(VoxelEngine::item_body::within_pickup(farlands::Vec3{0.0f, 12.5f, 0.0f}, 1.0, feet));
}

TEST_CASE("a flat shape keeps the thickness floor") {
    // A sprite's mesh is a plane; the floor is what gives it volume to collide with.
    const Shape body = VoxelEngine::item_body::build(
        {Box{{0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f}}}, VoxelEngine::item_body::body_scale(1));
    // A plane has no thickness, so the body takes the floor: volume to collide with,
    // and the drawn quad is what the player sees.
    CHECK(near(body.size.z, VoxelEngine::item_body::kItemThickness));
    CHECK(near(body.size.x, 0.5));
    // The table's half extents are floored, or a solver would be handed a box with no
    // thickness to push out of; the points stay on the box's own surface.
    CHECK(near(body.halves[0].z, VoxelEngine::item_body::kMinHalfExtent));
    CHECK(near(body.halves[0].x, 0.25));
    const Shape thin = VoxelEngine::item_body::build(
        {Box{{0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}}}, 0.5f);
    CHECK(near(thin.size.x, VoxelEngine::item_body::kItemThickness));
    CHECK(near(thin.inertia.x, thin.inertia.y));
}
