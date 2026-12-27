#ifndef FARLANDS_ENTITY_PUSH_HPP
#define FARLANDS_ENTITY_PUSH_HPP

// -----------------------------------------------------------------------------
// Entity against entity: the half of a body's motion that is not the world.
//
// The voxel resolver stops a body at terrain and stops at nothing else, so two
// bodies in one place were not a thing the engine could see: a goblin walked
// through the player and through its own pack, and five of them read as one
// silhouette. The game's answer is a pairwise push on intersecting boxes,
// and this is that arithmetic, kept out of the tick so it can be checked on
// its own:
//
//   * the two boxes have to INTERSECT. The game gets this from the query that
//     finds the neighbours by bounding box; here the boxes
//     are the caller's, so the test is part of the call;
//   * the pair is decided on the LARGER of the two centre gaps, horizontally, and a
//     pair whose centres are coincident is left alone — there is no direction to
//     pick. That is the game's own epsilon and its own hole, and it is why the
//     gap to measure is the walk's, not this function's;
//   * the push is normalised by the SQUARE ROOT of that gap rather than by its
//     length, and the factor is capped at one, so a pair a block apart or further is
//     pushed the full `kEntityPush` and a pair that barely overlaps is nudged less;
//   * each body takes its delta as VELOCITY (the push adds to the delta
//     movement) and the world then stops it at terrain, which is what makes a pack
//     spread out instead of stacking up.
//
// Core types only: no scene, no registry, no resolver and no engine header, so the test
// binary reads the numbers. `farlands::Vec3` from core/base_types.hpp is the same three
// floats the client's vectors hold, so the arithmetic below is unchanged to the
// bit; the caller converts once at its own boundary instead of this file
// carrying engine types with it.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"

#include <cstddef>

namespace VoxelEngine {

// One tick's full-strength push, in blocks a tick: 0.05 at 20 Hz is a block a second, which is
// the game's own number and the reason a pressed-in crowd separates rather than jitters.
inline constexpr float kEntityPush = 0.05f;

// A body as the collision resolver sees it: feet at the BOTTOM CENTRE and the size of the box
// above them, which is 0.6 x 1.8 x 0.6 for both the player and a goblin.
struct PushBody {
    farlands::Vec3 feet;
    farlands::Vec3 size;
};

struct PushPair {
    bool touching = false;  // the two boxes intersect at all
    // Velocity to add to each body, horizontal only. `b` is the exact negation of `a`: one push
    // shared, so the pair separates by twice the delta no matter which side asks.
    farlands::Vec3 a;
    farlands::Vec3 b;
};

// The push for one pair, or `touching == false` when the boxes do not intersect (and both
// deltas zero when they intersect but share a centre).
[[nodiscard]] PushPair push_apart(const PushBody& a, const PushBody& b,
                                  float strength = kEntityPush);

// The whole crowd, in one call: every pair in `bodies` (and the player, when they are one of
// them) summed into one delta per body in `out`.
//
// The pairwise walk at 100 bodies is ~10,000 box tests a tick. This is the same solve,
// in one call, with nothing allocated: a broad phase rejects pairs too far apart to touch, and the
// surviving pairs go through `push_apart`, whose arithmetic is unchanged. Each pair pushes both
// bodies once, so a body's delta is the sum of its neighbours' pushes exactly as the per-pair form
// would leave it — `tests/test_entity_push.cpp` pins that.
//
// The player is a body in the list rather than a special case: their own summed delta is simply
// theirs. `out_count` entries are written (missing ones are skipped rather than computed).
void push_apart_all(const PushBody* bodies, std::size_t count, farlands::Vec3* out,
                    std::size_t out_count, float strength = kEntityPush);

} // namespace VoxelEngine

#endif // FARLANDS_ENTITY_PUSH_HPP
