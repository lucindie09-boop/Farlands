#ifndef FARLANDS_CORE_ITEM_DROP_LIFE_HPP
#define FARLANDS_CORE_ITEM_DROP_LIFE_HPP

// What happens to a dropped item after it lands: two piles of one kind become one, a pile
// the inventory takes flies to the chest, and an old pile fades out before it is removed.
//
// All three were rules of `src/godot_bindings/dropped_items_merge.cpp` and
// `dropped_items.cpp`, written on Godot's `Dictionary`, so a second renderer would have had
// to write them again. They are here as data in and data out -- a pile is four numbers, a
// flight is two points and a clock -- so the game's drop node and V1 answer with one rule.
//
// The numbers are the game's own and are part of the rule: two heaps meet at half a block,
// a merge pops the drawn size for a fifth of a second, the collect takes 0.16 s over a lifted
// arc and shrinks to 15 percent, and a pile lives five minutes and fades over its last eight
// seconds.

#include "core/base_types.hpp"
#include "core/item_body_shape.hpp"

#include <cstdint>

namespace VoxelEngine {
namespace item_body {

// The inventory's own stack cap: what one pile can hold, and so the most two can merge into.
inline constexpr int32_t kMaxStack = 64;
// How close two piles of one kind must be to merge: sideways air, and vertical air measured
// on its own.
inline constexpr float kMergeGap = 0.5f;
inline constexpr float kMergeDropGap = 0.25f;
// Under this speed a body counts as lying still, whatever its rest timer says.
inline constexpr float kMergeStillSpeed = 0.1f;
// The pop a merge plays on the drawn size: a half sine, so it starts and ends flat.
inline constexpr float kPopTime = 0.2f;

// The collect flight: seconds, the height it lifts above the straight line, how small it
// shrinks, and how high up the body it is pulled to (the chest).
inline constexpr float kCollectTime = 0.16f;
inline constexpr float kCollectLift = 0.45f;
inline constexpr float kCollectShrink = 0.15f;
inline constexpr float kCollectHeight = 1.1f;

// How long a pile lies there, and the last stretch of that spent fading out.
inline constexpr double kLifetime = 300.0;
inline constexpr double kFadeTime = 8.0;

// One pile, as the three rules need it.
struct Pile {
    int32_t block_id = 0;
    int32_t count = 1;
    farlands::Vec3 position;
    // The body's half extents, which is what "touching" is measured on.
    farlands::Vec3 half;
    // Seconds in the world.
    double age = 0.0;
    farlands::Vec3 velocity;
    farlands::Vec3 spin;
};

// The motion a merge leaves the survivor with. When both were moving, the momenta add --
// each weighted by its own count -- so two stacks meeting carry on somewhere between the
// two. When only one was moving it carries: a pile lying on the ground has no business
// pulling a moving stack to a stop.
struct Motion {
    farlands::Vec3 velocity;
    farlands::Vec3 spin;
};

// Whether two piles are one pile waiting to happen: the same kind, counts that add up inside
// a stack, and their boxes lying close enough to read as touching.
[[nodiscard]] bool can_merge(const Pile& a, const Pile& b);

// Which of a pair takes the other on: the fuller pile, and on a tie the older one. A full tie
// goes to the pile that was there first, so a caller compares and never swaps on equality.
[[nodiscard]] bool is_more(const Pile& a, const Pile& b);

// What the merged pile's motion is: see `Motion`.
[[nodiscard]] Motion merge_motion(const Pile& survivor, const Pile& joining);

// The age a merged pile takes: the younger of the two clocks, so a merge cannot be collected
// the instant the newer part lands and the whole pile lives out that part's own time.
[[nodiscard]] double merged_age(const Pile& a, const Pile& b);

// One collect flight: from where the pile lay to the chest, fixed when it starts -- a player
// walking through a collection does not drag it around -- and a clock from 0 to 1.
struct Flight {
    farlands::Vec3 from;
    farlands::Vec3 to;
    float t = 0.0f;
    // The drawn size when the flight began; the flight shrinks it.
    float scale = 1.0f;
};

// A progress step of `delta` seconds, clamped to 1.
[[nodiscard]] float flight_progress(const Flight& flight, float delta);

// The point along the arc: a quadratic from `from` to `to` with its control lifted above the
// straight line, so the pile comes up out of the ground and in rather than sliding through it.
// The ease is the arrival's: quick off the ground, settling into the chest.
[[nodiscard]] farlands::Vec3 flight_position(const Flight& flight, float t);

// The drawn size at `t`: the flight's own scale, shrunk toward `kCollectShrink`.
[[nodiscard]] float flight_scale(const Flight& flight, float t);

// Where a collected pile is headed: `feet` raised to the chest.
[[nodiscard]] farlands::Vec3 collect_target(const farlands::Vec3& feet);

// The pile's opacity by its age: 1 until its last `kFadeTime` seconds, then a straight line
// down to 0 at `kLifetime`.
[[nodiscard]] float fade_of(double age);

// True once a pile's age has reached `kLifetime`, so it is removed.
[[nodiscard]] bool expired(double age);

} // namespace item_body
} // namespace VoxelEngine

#endif // FARLANDS_CORE_ITEM_DROP_LIFE_HPP
