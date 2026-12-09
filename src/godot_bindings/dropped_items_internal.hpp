#ifndef FARLANDS_GODOT_BINDINGS_DROPPED_ITEMS_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_DROPPED_ITEMS_INTERNAL_HPP

// The numbers and the one helper the dropped-items TUs share. They live here rather
// than in each .cpp because they are one rule written in several places otherwise:
// the frame's substep, the body's scale and the draw all read kBaseScale, and a
// change to it that reached only one of them would draw a body at one size and solve
// it at another.
#include "core/item_body_shape.hpp"
#include "core/item_drop_life.hpp"

#include <cstdint>

namespace dropped_items {

// How far along the aim a thrown item starts, and how far below the eye.
inline constexpr double kSpawnForward = 0.45;
inline constexpr double kSpawnDown = 0.12;
// The throw, at full strength.
inline constexpr double kThrowSpeed = 6.0;
inline constexpr double kThrowVary = 0.20;
inline constexpr double kThrowUp = 0.35;

// How big a dropped item is, as a fraction of the cell its shape was authored in,
// and how much bigger a pile of more than one is drawn and solved. The numbers live
// in `core/item_body_shape.hpp` now, because a second renderer solves the same body:
// this header names them for the drop node's own callers, and a change there reaches
// both without a second copy to forget.
inline constexpr double kBaseScale = VoxelEngine::item_body::kBaseScale;
inline constexpr double kMergeScaleStep = VoxelEngine::item_body::kMergeScaleStep;
inline constexpr double kMergeScaleMax = VoxelEngine::item_body::kMergeScaleMax;

// The pile's life -- the stack cap, the merge distances, the pop, the collect flight, the
// lifetime and the fade -- is `core/item_drop_life.hpp`'s now, because V1 runs the same rules.
// These names are the node's own spelling of those numbers, and a change there reaches both
// renderers without a second copy to forget. The pop's growth, which is drawing and not a rule,
// stays here.
inline constexpr int32_t kMaxStack = VoxelEngine::item_body::kMaxStack;
inline constexpr double kMergeGap = VoxelEngine::item_body::kMergeGap;
inline constexpr double kMergeDropGap = VoxelEngine::item_body::kMergeDropGap;
inline constexpr double kMergeStillSpeed = VoxelEngine::item_body::kMergeStillSpeed;
inline constexpr double kPopTime = VoxelEngine::item_body::kPopTime;
inline constexpr double kPopGrowth = 0.22;
inline constexpr double kPopGrowthAtMax = 0.5;

// How finely each of a body's boxes has its surface laid out in points, per axis.
inline constexpr int32_t kSurfacePoints = VoxelEngine::item_body::kSurfacePoints;
// The least thickness an item is collided with, in blocks. A numerical floor and not
// a shape: an item is its own mesh's bounds, and the floor only keeps a degenerate
// mesh from producing a body with no volume at all.
inline constexpr double kItemThickness = VoxelEngine::item_body::kItemThickness;
// A body is stepped in slices this long at most, so a fast throw cannot pass through
// a block between two frames. The number is the core module's, because V1 slices by it too.
inline constexpr double kMaxSubstep = VoxelEngine::item_body::kMaxSubstep;

// The item is picked up when the player's feet are within this of it, and not before
// the throw that put it there has had time to leave. The two numbers and the test itself
// are `core/item_body_shape.hpp`'s (`within_pickup`), because V1 collects a pile too.
inline constexpr double kPickupRadius = VoxelEngine::item_body::kPickupRadius;
inline constexpr double kPickupDelay = VoxelEngine::item_body::kPickupDelay;
// The collect flight: seconds, the height it lifts above the straight line, how small
// it shrinks, and how high up the body it is pulled to (the chest).
inline constexpr double kCollectTime = VoxelEngine::item_body::kCollectTime;
inline constexpr double kCollectLift = VoxelEngine::item_body::kCollectLift;
inline constexpr double kCollectShrink = VoxelEngine::item_body::kCollectShrink;
inline constexpr double kCollectHeight = VoxelEngine::item_body::kCollectHeight;

// How long an item lies there, and the last stretch of that spent fading out.
inline constexpr double kLifetime = VoxelEngine::item_body::kLifetime;
inline constexpr double kFadeTime = VoxelEngine::item_body::kFadeTime;
// How long an item's light takes to play out, in seconds: the cell light is a step
// function of position, so a body rolling across a boundary would otherwise change
// brightness in one frame. 0 disables it.
inline constexpr double kLightEaseTime = 0.15;

// godot's vectors are real_t (float here), so max of a float expression and a double
// literal does not deduce. Mixed-width maxima go through this instead.
inline double dmax(double a, double b) { return a > b ? a : b; }

} // namespace dropped_items

#endif // FARLANDS_GODOT_BINDINGS_DROPPED_ITEMS_INTERNAL_HPP
