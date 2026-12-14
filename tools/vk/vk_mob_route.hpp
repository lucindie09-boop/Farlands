#ifndef FARLANDS_VK_MOB_ROUTE_HPP
#define FARLANDS_VK_MOB_ROUTE_HPP

// -----------------------------------------------------------------------------
// V1's mob route: one planned way along the game's own nav field.
//
// `src/pathfinding/nav_field.*` is the rule -- a bounded backward Dijkstra from the goal,
// answering every body that chases it -- and this is the adapter: it classifies the streamed
// world with the game's one block-to-cell rule (`src/pathfinding/block_class.hpp`), builds
// the field around the two ends, and hands back the waypoints as world positions.
//
// Godot-free and map-agnostic on purpose: the demo builds the same field over a small
// synthetic world, so the route a goblin walks can be printed by a machine with no window.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/chunk_map.hpp"
#include "pathfinding/nav_view.hpp"

#include <cstdint>
#include <vector>

namespace vk1 {
namespace detail {

// ---------------------------------------------------------------------------
// The chase's give-up (ported from the game's own clock)
//
// `goblin_move.cpp` presses at a rise with a clock on it, and drops the route when the clock
// runs out: `_give_up` clears the route, because asking again from the same cell comes back
// with the same wall. The game keeps that clock per obstacle the body presses at; V1's chase
// has one plain gap, so the clock is on the gap: three seconds without closing it by a quarter
// block drops the route, presses straight at the target, and refuses to re-plan the same head
// for two seconds after that. The clock is the caller's state, in V1's own terms.
inline constexpr int32_t kGiveUpTicks = 60;      // 3 s at the game's 20 Hz
inline constexpr int32_t kRefuseTicks = 40;      // 2 s in which that head is not re-planned
inline constexpr float kProgressBlocks = 0.25f;  // a quarter block closer counts as progress

struct RouteGiveup {
    float start_gap = 0.0f;     // the gap when the current route was first walked
    float best_gap = 0.0f;      // the closest the body has come on it
    int32_t stalled_ticks = 0;  // ticks since the gap last closed
    int32_t refuse_ticks = 0;   // ticks left in which the same head is refused
    int32_t gave_up = 0;        // routes this body has dropped this run
    // The navigation trace's tally, on the same struct the body already carries so there is no
    // second per-body route state: how many times a route was planned again or dropped, and the
    // last reason word for it, printed by `nav_trace::report`. The game keeps the same pair as
    // `needs_replan_` and `replan_reason_` on the goblin; V1 counts them. Empty until one happens.
    int32_t replans = 0;
    const char* last_reason = "";
};

// One tick of the clock. `gap` is the body's distance to its target this tick and `chasing`
// says whether it is walking a route at all; a body that is not chasing forgets its clock.
// True on the tick the route must be dropped, with `reason` naming it for the run's line and
// `gained` the blocks the body closed over the whole attempt.
[[nodiscard]] bool tick_giveup(RouteGiveup& clock, float gap, bool chasing, const char** reason,
                               float& gained);

// The world's cells as the planner reads them. A cell in a chunk the map has not built reads
// as AIR there; the field's bound is what keeps a route inside the loaded ring in practice.
[[nodiscard]] VoxelEngine::nav::NavView::Sampler sampler_for(const VoxelEngine::ChunkMap& map);

// A route from `feet` to `goal`, in world blocks, the first step first: one waypoint per cell,
// at the centre of the support block's top (where a body's feet rest). `body_height` is the
// body's own, so a goblin walks under a roof the player cannot. False when the field does not
// hold the body -- no surface under its feet, or the goal out of reach of the box -- which the
// caller answers by walking straight at the target, as V1 did before there was a planner.
[[nodiscard]] bool plan_route(const VoxelEngine::nav::NavView::Sampler& sampler,
                              const farlands::Vec3& feet, const farlands::Vec3& goal,
                              float body_height, std::vector<farlands::Vec3>& out);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOB_ROUTE_HPP
