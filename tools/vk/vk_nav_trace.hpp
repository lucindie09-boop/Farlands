#ifndef FARLANDS_VK_NAV_TRACE_HPP
#define FARLANDS_VK_NAV_TRACE_HPP

// -----------------------------------------------------------------------------
// The navigation trace: what a body's route is doing, and where it has been.
//
// The game's recorder (`src/godot_bindings/nav_trace.hpp`) watches every plan a goblin asks
// for and writes `user://nav_trace.txt`. This is the V1 half of the same idea, smaller: a route
// is invisible, so a body pressed at a rise and a body walking the long way round look alike in
// the picture, and the only way to tell them apart is to read the route's numbers.
//
// Two halves, both fed from the frame:
//
//   * `frame` walks every live body once a frame from `Mobs::body_feet` and keeps, a body, the
//     cell it is standing in and the cells it has left behind (a breadcrumb trail). A body that
//     has not changed cell since the last look is stuck, and the seconds it has been there are
//     read off the steady clock rather than a frame count: a slow frame must not read as a
//     calm one.
//   * `overlay` draws that trail as thin amber wire boxes -- one a cell, at most `kTrailMax`
//     cells in the whole frame, oldest dropped first. Amber because the paste ghost is cyan and
//     a hitbox is red, and amber is a colour no block in the world has.
//
// The printed line comes from `Mobs::print_summary`, which is the one place that can see a
// body's route as well as its feet (`tools/vk/vk_mobs_model.cpp`). It says the mode the body is
// in, the cells still to walk, the cell the route's head is in, how long it has been in the
// cell it stands in, and -- since the route's own state carries them (`RouteGiveup::replans` and
// `RouteGiveup::last_reason`, `tools/vk/vk_mob_route.hpp`) -- how many times the route was
// planned again or dropped, with the last reason word for it. The game's vocabulary where one
// exists: `not getting closer (stuck)` for a give-up; `target moved`, `stroll picked` and
// `pile moved` are V1's own words for its own three re-plan sites.
//
// Nothing here changes what the game does: a breadcrumb, a printed line and a box a cell.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"

#include <cstdint>

namespace vk1 {

class Overlay;

namespace detail {

class Mobs;

namespace nav_trace {

// Cells the trail may draw in one frame. A route is a dozen cells and a chase a few dozen; past
// this the picture is lines rather than a trace, and the oldest cells are dropped.
inline constexpr int32_t kTrailMax = 64;
// Bodies the frame walk keeps state for, in spawn order. A crowd larger than this is capped by
// the spawn rule long before it reaches here.
inline constexpr int32_t kBodyMax = 32;

// Once a frame, from `draw_debug_marks`: records each live body's cell and appends it to its
// trail. Cheap -- one floor, one compare and at most one push a body.
void frame(const Mobs& mobs);

// Draws the breadcrumbs. Called from `draw_debug_marks` only when the run asked for a debug
// overlay, so an ordinary picture keeps the world it drew.
void overlay(Overlay& out);

// One line a body a run, from `Mobs::print_summary`. `cells_left` is the route's remaining
// waypoints and `head` its next one; `mode` is the body's own state word; `replans` and `reason`
// are the route's own tally (`RouteGiveup`), the reason word printed only when one is set.
void report(int32_t index, const char* name, const char* mode, int32_t cells_left, bool has_head,
            const farlands::Vec3& head, int32_t replans, const char* reason);

} // namespace nav_trace
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_NAV_TRACE_HPP
