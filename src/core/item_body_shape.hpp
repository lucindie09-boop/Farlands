#ifndef FARLANDS_CORE_ITEM_BODY_SHAPE_HPP
#define FARLANDS_CORE_ITEM_BODY_SHAPE_HPP

// What a dropped item IS, as a rigid body: the boxes it is solved as, the centre it
// turns about, its size, its inertia, the radius its broad phase uses, and the points
// its contacts turn it by.
//
// This rule used to live only in `src/godot_bindings/dropped_items_body.cpp`, written
// on Godot's `Array` of `Dictionary` boxes, so a second renderer could not ask it and
// would have had to write a copy -- the very thing this tree keeps out. The maths is
// the same maths, moved to core types: which boxes a block has stays with the caller
// (the game asks its shape registry, an item asks its mesh's bounds), and everything
// that follows from those boxes is here.
//
// The numbers are the game's own and are the rule, not decoration: a dropped block is
// half its cell (`kBaseScale`), a pile grows by a quarter of that per doubling of its
// count up to twice the base, and a body's surface is sampled three points to an axis
// for its contacts.

#include "core/base_types.hpp"

#include <cstdint>
#include <vector>

namespace VoxelEngine {
namespace item_body {

// A shape box, in the cell's own space, before any scaling.
struct Box {
    farlands::Vec3 lo;
    farlands::Vec3 hi;
};

// How big a dropped item is against the cell its shape was authored in, and how much
// bigger a pile of more than one is drawn and solved.
inline constexpr float kBaseScale = 0.5f;
inline constexpr float kMergeScaleStep = 0.25f;
inline constexpr float kMergeScaleMax = 2.0f;
// How finely each of a body's boxes has its surface laid out in points, per axis.
inline constexpr int32_t kSurfacePoints = 3;
// The least thickness an item is collided with, in blocks: a numerical floor so a
// degenerate mesh cannot produce a body with no volume at all.
inline constexpr float kItemThickness = 0.01f;
// A body is stepped in slices this long at most, so a fast throw cannot pass through a
// block between two frames. The game's drop node and V1 both slice by it, so a body falls
// the same way in either renderer.
inline constexpr float kMaxSubstep = 1.0f / 120.0f;
// The least HALF extent the shape table is handed, per axis. A sprite's box is a plane
// and its half extents are zero, which a contact cannot be pushed out of; the game's own
// row floors them at this, so the solver reads the same box from either renderer.
inline constexpr float kMinHalfExtent = 0.01f;

// The pile is taken when the player's feet are within this much of it, and not before the
// throw that put it there has had time to leave.
inline constexpr float kPickupRadius = 1.2f;
inline constexpr float kPickupDelay = 0.6f;

// Whether a pile at `at`, `age` seconds old, may be taken by a body whose feet are at
// `feet`: close enough sideways to be underfoot, and close enough vertically that a pile on
// a ledge above is not collected from the floor. The game's drop node and V1 both ask this,
// so a pile is reached from the same distance in either renderer.
[[nodiscard]] bool within_pickup(const farlands::Vec3& at, double age, const farlands::Vec3& feet);

// The body a shape becomes once `build` has run.
struct Shape {
    // The boxes, scaled about the centre of their bounds, still in cell space: the
    // drawn thing and the solved thing are one box in one place.
    std::vector<Box> boxes;
    // The body's origin in cell space -- the centre of the bounds, which is also the
    // node's origin in the game's own drop.
    farlands::Vec3 centre;
    farlands::Vec3 size;
    farlands::Vec3 half;
    // Diagonal inertia about the origin, unit mass: the solve's impulse denominator
    // has already taken 1/m to be 1.
    farlands::Vec3 inertia;
    // The broad-phase radius, from the origin.
    float reach = 0.0f;
    // The shape table's own rows: each box relative to the origin, its half extents
    // (floored at `kMinHalfExtent`, because a solver cannot push out of a flat box), and
    // the points that are the boxes' shells.
    std::vector<farlands::Vec3> offsets;
    std::vector<farlands::Vec3> halves;
    std::vector<farlands::Vec3> points;
};

// The factor a pile of `count` is drawn and solved at, on top of the base scale: one
// item is 1.0, and a pile grows by `kMergeScaleStep` per doubling of the count, up to
// `kMergeScaleMax`.
[[nodiscard]] float merge_scale(int32_t count);

// The cell a dropped item of this shape spans, `kBaseScale * merge_scale(count)` of
// its own boxes: the scale a drop and a merge both use, so the drawn pile and the
// solved one cannot drift apart.
[[nodiscard]] float body_scale(int32_t count);

// `boxes` shrunk about the centre of their bounds. Nothing is returned for an empty
// list: a shape with no box has no body, and the caller decides what it meant.
[[nodiscard]] std::vector<Box> scaled_boxes(const std::vector<Box>& boxes, float scale);

// The whole body: the boxes scaled about their centre, then everything that follows
// from them. An empty box list yields a body with no boxes and all-zero numbers; the
// caller that has a block always has at least one box.
[[nodiscard]] Shape build(const std::vector<Box>& boxes, float scale);

// The centre of the bounds of `boxes`, in cell space.
[[nodiscard]] farlands::Vec3 bounds_centre(const std::vector<Box>& boxes);

// A box's size with the thickness floor applied, so a flat item still has volume.
[[nodiscard]] farlands::Vec3 floored_size(const farlands::Vec3& size);

} // namespace item_body
} // namespace VoxelEngine

#endif // FARLANDS_CORE_ITEM_BODY_SHAPE_HPP
