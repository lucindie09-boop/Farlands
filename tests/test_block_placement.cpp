// The placement rules, pinned one family at a time.
//
// These are the numbers the placement rule produces for each family, extracted so
// the test can build a family directly instead of a block table: the rule takes its
// family as an argument (world/block_placement.hpp), which is what makes the
// arithmetic checkable without a registry.

#include "doctest.h"

#include "world/block_placement.hpp"

#include <cstdint>

using VoxelEngine::BlockRegistry;
using namespace VoxelEngine::placement;

namespace {

constexpr int32_t kBottom = 10;
constexpr int32_t kTop = 11;
constexpr int32_t kFull = 12;

BlockRegistry::SlabFamily slab_family() {
    BlockRegistry::SlabFamily family;
    family.bottom = kBottom;
    family.top = kTop;
    family.full = kFull;
    return family;
}

constexpr int32_t kBase = 20;
constexpr int32_t kSouth = 21;
constexpr int32_t kEast = 22;
constexpr int32_t kWest = 23;
constexpr int32_t kNorthUp = 24;
constexpr int32_t kSouthUp = 25;
constexpr int32_t kEastUp = 26;
constexpr int32_t kWestUp = 27;

BlockRegistry::StairFamily stair_family() {
    BlockRegistry::StairFamily family;
    family.base = kBase;
    family.s = kSouth;
    family.e = kEast;
    family.w = kWest;
    family.n_up = kNorthUp;
    family.s_up = kSouthUp;
    family.e_up = kEastUp;
    family.w_up = kWestUp;
    return family;
}

constexpr int32_t kWall = 30;
constexpr int32_t kWallFull = 31;

BlockRegistry::WallFamily wall_family() {
    BlockRegistry::WallFamily family;
    family.base = kWall;
    family.full = kWallFull;
    return family;
}

Aim aim_at(int32_t cx, int32_t cy, int32_t cz, int32_t target, int32_t hit_block, float nx,
           float ny, float nz, float px, float py, float pz) {
    Aim aim;
    aim.cell[0] = cx;
    aim.cell[1] = cy;
    aim.cell[2] = cz;
    aim.hit_cell[0] = cx;
    aim.hit_cell[1] = cy;
    aim.hit_cell[2] = cz;
    aim.target_block = target;
    aim.hit_block = hit_block;
    aim.hit_normal = farlands::Vec3{nx, ny, nz};
    aim.hit_point = farlands::Vec3{px, py, pz};
    return aim;
}

} // namespace

TEST_CASE("placement: a slab merges with the half already in the front cell") {
    const BlockRegistry::SlabFamily family = slab_family();
    int32_t cell[3] = {4, 5, 6};

    const Aim over_bottom = aim_at(4, 5, 6, kBottom, kBottom, 0.0f, 1.0f, 0.0f, 4.5f, 6.0f, 6.5f);
    CHECK(merge_slab(family, kBottom, over_bottom, cell) == kFull);
    CHECK(cell[0] == 4);
    CHECK(cell[1] == 5);
    CHECK(cell[2] == 6);

    const Aim over_top = aim_at(4, 5, 6, kTop, kTop, 0.0f, -1.0f, 0.0f, 4.5f, 5.0f, 6.5f);
    CHECK(merge_slab(family, kTop, over_top, cell) == kFull);
}

TEST_CASE("placement: a slab's clicked face picks the half") {
    const BlockRegistry::SlabFamily family = slab_family();
    int32_t cell[3] = {0, 0, 0};

    // +Y sits the bottom half on the surface; -Y hugs the ceiling with the top half.
    const Aim top_face = aim_at(0, 0, 0, 0, 0, 0.0f, 1.0f, 0.0f, 0.5f, 0.0f, 0.5f);
    CHECK(merge_slab(family, kBottom, top_face, cell) == kBottom);
    const Aim bottom_face = aim_at(0, 0, 0, 0, 0, 0.0f, -1.0f, 0.0f, 0.5f, 1.0f, 0.5f);
    CHECK(merge_slab(family, kTop, bottom_face, cell) == kTop);

    // A side face splits at half its height: the lower half is the bottom slab.
    const Aim low_side = aim_at(0, 0, 0, 0, 0, 1.0f, 0.0f, 0.0f, 0.0f, 0.3f, 0.5f);
    CHECK(merge_slab(family, kBottom, low_side, cell) == kBottom);
    const Aim high_side = aim_at(0, 0, 0, 0, 0, 1.0f, 0.0f, 0.0f, 0.0f, 0.7f, 0.5f);
    CHECK(merge_slab(family, kBottom, high_side, cell) == kTop);
}

TEST_CASE("placement: a slab that completes a half moves the write onto that cell") {
    const BlockRegistry::SlabFamily family = slab_family();
    int32_t cell[3] = {1, 2, 3};

    Aim aim = aim_at(1, 2, 3, 0, kBottom, 0.0f, 1.0f, 0.0f, 1.5f, 2.0f, 3.5f);
    aim.hit_cell[0] = 5;
    aim.hit_cell[1] = 2;
    aim.hit_cell[2] = 3;
    CHECK(merge_slab(family, kBottom, aim, cell) == kFull);
    CHECK(cell[0] == 5);
    CHECK(cell[1] == 2);
    CHECK(cell[2] == 3);

    // The top half's underside completes it the same way.
    Aim underside = aim_at(1, 2, 3, 0, kTop, 0.0f, -1.0f, 0.0f, 1.5f, 3.0f, 3.5f);
    underside.hit_cell[0] = 6;
    underside.hit_cell[1] = 2;
    underside.hit_cell[2] = 3;
    CHECK(merge_slab(family, kTop, underside, cell) == kFull);
    CHECK(cell[0] == 6);
}

TEST_CASE("placement: the opposite face over a half is a new half, not a merge") {
    const BlockRegistry::SlabFamily family = slab_family();
    int32_t cell[3] = {0, 0, 0};

    // A +Y click on a top half does not complete it: the bottom half lands beside it.
    Aim top_half = aim_at(0, 0, 0, 0, kTop, 0.0f, 1.0f, 0.0f, 0.5f, 1.0f, 0.5f);
    CHECK(merge_slab(family, kBottom, top_half, cell) == kBottom);
    CHECK(cell[1] == 0);

    // And a -Y click on a bottom half does not either.
    Aim bottom_half = aim_at(0, 0, 0, 0, kBottom, 0.0f, -1.0f, 0.0f, 0.5f, 0.0f, 0.5f);
    CHECK(merge_slab(family, kTop, bottom_half, cell) == kTop);
}

TEST_CASE("placement: a stair turns to the player's quadrant on a horizontal face") {
    const BlockRegistry::StairFamily family = stair_family();
    // A player east of the cell looks west, so the step faces west.
    const Aim top_face = aim_at(0, 0, 0, 0, 0, 0.0f, 1.0f, 0.0f, 0.5f, 0.0f, 0.5f);
    CHECK(rotate_stair(family, top_face, farlands::Vec3{5.0f, 0.0f, 0.5f}) == kWest);
    CHECK(rotate_stair(family, top_face, farlands::Vec3{-5.0f, 0.0f, 0.5f}) == kEast);
    CHECK(rotate_stair(family, top_face, farlands::Vec3{0.5f, 0.0f, 5.0f}) == kBase);
    CHECK(rotate_stair(family, top_face, farlands::Vec3{0.5f, 0.0f, -5.0f}) == kSouth);

    // The underside is the upside-down form of the same quadrant.
    const Aim underside = aim_at(0, 0, 0, 0, 0, 0.0f, -1.0f, 0.0f, 0.5f, 1.0f, 0.5f);
    CHECK(rotate_stair(family, underside, farlands::Vec3{5.0f, 0.0f, 0.5f}) == kWestUp);
    CHECK(rotate_stair(family, underside, farlands::Vec3{0.5f, 0.0f, 5.0f}) == kNorthUp);
}

TEST_CASE("placement: a stair's side face turns against the clicked face") {
    const BlockRegistry::StairFamily family = stair_family();

    const Aim east_face = aim_at(0, 0, 0, 0, 0, 1.0f, 0.0f, 0.0f, 1.0f, 0.2f, 0.5f);
    CHECK(rotate_stair(family, east_face, farlands::Vec3{0.5f, 0.0f, 0.5f}) == kWest);
    const Aim west_face = aim_at(0, 0, 0, 0, 0, -1.0f, 0.0f, 0.0f, 0.0f, 0.2f, 0.5f);
    CHECK(rotate_stair(family, west_face, farlands::Vec3{0.5f, 0.0f, 0.5f}) == kEast);
    const Aim south_face = aim_at(0, 0, 0, 0, 0, 0.0f, 0.0f, 1.0f, 0.5f, 0.2f, 1.0f);
    CHECK(rotate_stair(family, south_face, farlands::Vec3{0.5f, 0.0f, 0.5f}) == kBase);
    const Aim north_face = aim_at(0, 0, 0, 0, 0, 0.0f, 0.0f, -1.0f, 0.5f, 0.2f, 0.0f);
    CHECK(rotate_stair(family, north_face, farlands::Vec3{0.5f, 0.0f, 0.5f}) == kSouth);

    // The upper quarter of a side face is the upside-down stair.
    const Aim high_east = aim_at(0, 0, 0, 0, 0, 1.0f, 0.0f, 0.0f, 1.0f, 0.9f, 0.5f);
    CHECK(rotate_stair(family, high_east, farlands::Vec3{0.5f, 0.0f, 0.5f}) == kWestUp);
}

TEST_CASE("placement: a wall thickens into its solid form and leaves the full block alone") {
    const BlockRegistry::WallFamily family = wall_family();
    CHECK(merge_wall(family, kWall, kWall) == kWallFull);
    CHECK(merge_wall(family, kWall, 0) == kWall);
    CHECK(merge_wall(family, kWall, kWallFull) == kWall);
    // The full block is not re-thickened into itself, and it keeps its own id.
    CHECK(merge_wall(family, kWallFull, kWall) == kWallFull);
}
