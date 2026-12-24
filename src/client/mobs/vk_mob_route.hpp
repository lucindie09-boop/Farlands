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

// The field's own node bound before the chase's escalation multiplies it (`vk_mob_route.cpp`):
// the trace's ASK line prints it as the plan's budget, the game's `expansions` slot.
inline constexpr int32_t kPlanNodeCap = 4000;

// The worker planner's budgets, the game's own numbers (`goblin_config.hpp`): a chase's
// expansions and milliseconds climb together on `Body::chase_search_scale` (1x to 8x, the
// game's kChaseMaxMs..kChaseBudgetLimitMs ratio), a stroll and a loot errand ask once at
// theirs. `PathService::submit` takes both; the field-less `plan_route` keeps its node cap.
inline constexpr int32_t kChaseExpansions = 20000;
inline constexpr double kChasePlanMs = 24.0;
inline constexpr int32_t kStrollExpansions = 4000;
inline constexpr double kStrollPlanMs = 8.0;
inline constexpr int32_t kLootExpansions = 12000;
inline constexpr double kLootPlanMs = 16.0;
// The most support cells one field answer carries: a longer route is walked to its end and
// asked again, which the per-tick clocks already do.
inline constexpr int32_t kRouteCellCap = 64;

// ---------------------------------------------------------------------------
// The chase's clocks and the route's tally
//
// The clocks themselves are `goblin_config.hpp`'s numbers, kept on the body beside the route
// (`vk_mobs.hpp`): the gap's progress rule, the stuck count, the random re-plan delay, the
// empty-route patience and the hunt/loot scan intervals are all below. `RouteGiveup` is what
// is left of the old give-up clock: the trace's tally -- how many times a route was planned
// again or dropped, the closest gap it ever closed to, and the last reason word, printed by
// `nav_trace::report`. The game keeps the same pair as `needs_replan_` and `replan_reason_`.

// The chase's own clocks, `goblin_config.hpp`'s numbers word for word: the gap has to close
// by more than 0.02 a tick or the stuck count runs; past kStuckTicks the body asks for a new
// plan, which itself waits a random kChaseRepathMin..kChaseRepathMax ticks and only when the
// route is empty or the target moved a block. A body whose plans keep answering empty has
// kChaseWaitTicks of patience before `_give_up` ends the fight.
inline constexpr float kStuckProgress = 0.02f;
inline constexpr int32_t kStuckTicks = 50;
inline constexpr int32_t kChaseRepathMin = 4;
inline constexpr int32_t kChaseRepathMax = 11;
inline constexpr int32_t kChaseWaitTicks = 60;
inline constexpr int32_t kHuntScanTicks = 10;

// Walking a route (`goblin_config.hpp`'s "Walking a route" and "Water" blocks, word for
// word): the probes' reach, the arrival test, the blocked/rise/hop clocks, the swim's
// lip give-up and shore scan, the plan timeout and the failed-answer retry. The rules
// themselves are `vk_mob_steer.cpp`'s port of `goblin_move.cpp`/`goblin_ground.cpp`.
inline constexpr double kStepProbe = 0.45;
inline constexpr double kFallProbe = 3.0;
inline constexpr double kClimbRise = 0.5;
inline constexpr double kRouteLevelSlack = 3.5;
// A route's move climbs at most one block (`NavCosts::max_rise`), while a drop may be
// `max_drop` (three, inside the slack above). The level test's two sides are therefore not
// symmetric: a waypoint blocks above the feet is never a legal next cell, and reading it as
// the body's level is how a body that fell off the route walks under the waypoint it cannot
// reach. Half a block of tolerance, the same as `kClimbRise`.
inline constexpr double kRouteRiseSlack = 1.5;
inline constexpr double kCornerPress = 0.6;
inline constexpr double kCornerJumpLead = 0.4;
inline constexpr int32_t kReplanAfterBlockedTicks = 4;
inline constexpr double kHopLeadTicks = 2.5;
inline constexpr double kHopMinSpeed = 0.078;
// The climb press's own window (`vk_mob_steer.cpp`'s climb_rise, the run-up the
// game does not have): the jump fires once the wall's face is this many ticks of
// travel away, so the arc peaks over the lip instead of at the foot. Six ticks is
// most of the probe's reach -- the press jumps near the edge of it.
inline constexpr double kClimbJumpLead = 6.0;
inline constexpr int32_t kRunupTicks = 8;
inline constexpr int32_t kHopRunupLimit = 3;
inline constexpr double kArriveDistance = 0.45;
inline constexpr double kArriveHeight = 0.35;
inline constexpr int32_t kPlanTimeoutTicks = 40;
inline constexpr int32_t kLipGiveUpTicks = 30;
inline constexpr int32_t kRiseGiveUpTicks = 40;
inline constexpr int32_t kRiseRefusalTicks = 200;
inline constexpr int32_t kFailedRetryTicks = 20;
inline constexpr int32_t kShoreReach = 12;
inline constexpr int32_t kShoreRescanTicks = 20;
// The run-away's (`goblin_config.hpp`'s fight block): how far off it aims, the height the
// aim carries, and how far down `_stand_over` scans for ground it can stand on.
inline constexpr double kFleeRadius = 8.0;
inline constexpr double kFleeScanDown = 8.0;
inline constexpr double kStrollUp = 4.0;
// The step/climb probes are solved as a player's box, not the goblin's shorter one
// (`goblin_ground.cpp`'s probe_box).
inline constexpr double kProbeBodyWidth = 0.6;
inline constexpr double kProbeBodyHeight = 1.8;

// The loot errand's, same file: the scan's five-tick rest, the pile search's flat radius and
// height bound, the take's own two reaches, the repath cadence and move threshold, the
// ten-second deadline, the one-second near-miss, and the spot a failure forgets for 200 ticks.
inline constexpr double kLootRange = 8.0;
inline constexpr double kLootLevel = 2.0;
inline constexpr int32_t kLootScanTicks = 5;
inline constexpr double kLootReach = 1.3;
inline constexpr double kLootTakeHeight = 1.2;
inline constexpr int32_t kLootRepathTicks = 10;
inline constexpr double kLootRepathMove = 0.1;
inline constexpr int32_t kLootErrandTicks = 200;
inline constexpr int32_t kLootNearMissTicks = 20;
inline constexpr int32_t kLootIgnoreTicks = 200;
inline constexpr double kLootIgnoreReach = 2.0;
inline constexpr double kLootForgottenReach = 0.5;

struct RouteGiveup {
    float best_gap = 0.0f;      // the closest the gap has come on the current chase
    int32_t stalled_ticks = 0;  // ticks since the gap last closed by kStuckProgress
    int32_t gave_up = 0;        // fights this body has ended on empty routes this run
    // The navigation trace's tally, on the same struct the body already carries so there is no
    // second per-body route state: how many times a route was planned again or dropped, and the
    // last reason word for it, printed by `nav_trace::report`. The game keeps the same pair as
    // `needs_replan_` and `replan_reason_` on the goblin; V1 counts them. Empty until one happens.
    int32_t replans = 0;
    const char* last_reason = "";
};

// The world's cells as the planner reads them. A cell in a chunk the map has not built reads
// as AIR there; the field's bound is what keeps a route inside the loaded ring in practice.
[[nodiscard]] VoxelEngine::nav::NavView::Sampler sampler_for(const VoxelEngine::ChunkMap& map);

// A route from `feet` to `goal`, in world blocks, the first step first: one waypoint per cell,
// at the centre of the support block's top (where a body's feet rest). `body_height` is the
// body's own, so a goblin walks under a roof the player cannot. False when the field does not
// hold the body -- no surface under its feet, or the goal out of reach of the box -- which the
// caller answers by walking straight at the target, as V1 did before there was a planner.
// `node_scale` multiplies the field's node cap: the chase escalates it when its plans keep
// answering empty (`vk_mob_fight.cpp`), every other caller leaves it at one.
[[nodiscard]] bool plan_route(const VoxelEngine::nav::NavView::Sampler& sampler,
                              const farlands::Vec3& feet, const farlands::Vec3& goal,
                              float body_height, std::vector<farlands::Vec3>& out,
                              int32_t node_scale = 1);

// Support cells -> the walk waypoints every route answer shares, `plan_route`'s own tail:
// one waypoint per cell at the centre of the support block's top (cell index + 1 is where a
// body's feet rest), first step first, and a support cell repeated inside one column kept
// once -- two nodes of one column share it, and a waypoint walked to twice is a body that
// stops twice. The worker's `PathResult` answers in the same support-cell convention
// (`PathService::to_support`, `NavField::route`), so `vk_mob_paths.cpp` converts through here.
void cells_to_waypoints(const std::vector<VoxelEngine::nav::NavNode>& cells,
                        std::vector<farlands::Vec3>& out);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOB_ROUTE_HPP
