// V1's mob route plumbing: the worker planner's frame-side half. See vk_mobs.hpp.
//
// The shape is the game's own (`goblin_plan.cpp` + `nav_route_cache.cpp`): `PathService`
// runs the A* + string-pull on a worker and `poll` hands the finished `PathResult`s back
// once a frame; `NavFieldService` answers a crowd from one shared field built on the same
// pool; a body whose ask got no synchronous answer carries the job id until the result
// lands, and the route is replaced THEN -- never cleared at ask time, which would read
// as "arrived".

#include "src/client/mobs/vk_mobs.hpp"

#include "src/client/mobs/vk_mob_route.hpp"
#include "src/client/mobs/vk_mob_steer.hpp"
#include "src/client/mobs/vk_mob_steer_internal.hpp"
#include "src/client/mobs/vk_nav_trace.hpp"

#include "core/mob_stroll.hpp"
#include "pathfinding/nav_field_service.hpp"
#include "pathfinding/nav_types.hpp"
#include "pathfinding/path_service.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

namespace vk1 {
namespace detail {

// The services, bound to one map: a streamed world's map outlives every job (the service
// borrows it, and each job's `ChunkMapNavSource` is a shared_ptr the task owns), so a new
// map is the only reason to rebuild them.
struct MobSim::NavState {
    const VoxelEngine::ChunkMap* map = nullptr;
    std::unique_ptr<VoxelEngine::nav::PathService> paths;
    std::unique_ptr<VoxelEngine::nav::NavFieldService> fields;
};

// Out of line so `nav_`'s complete type is the one Mobs is born and dies with.
MobSim::MobSim() = default;
MobSim::~MobSim() = default;

void MobSim::ensure_nav(const VoxelEngine::ChunkMap& map) {
    if (nav_ != nullptr && nav_->map == &map) return;
    nav_ = std::make_unique<NavState>();
    nav_->map = &map;
    nav_->paths = std::make_unique<VoxelEngine::nav::PathService>(map);
    nav_->fields = std::make_unique<VoxelEngine::nav::NavFieldService>(map);
}

void MobSim::poll_routes(const VoxelEngine::ChunkMap& map) {
    ensure_nav(map);
    // This frame's answer count, for the F3 page and the crowd's own line.
    route_drained_ = 0;
    if (pool_ == nullptr || nav_->paths == nullptr) return;
    for (const VoxelEngine::nav::PathResult& result : nav_->paths->poll()) {
        for (const std::unique_ptr<MobBody>& body : bodies_) {
            if (body->route_job != result.id) continue;
            // The walked cells are the plan's own support cells (`nodes`), the smoothed
            // `waypoints` the fallback -- the game's `_take_route` reads them the same way.
            const std::vector<VoxelEngine::nav::NavNode>& cells =
                result.nodes.empty() ? result.waypoints : result.nodes;
            accept_route(*body, body->route_role, cells, result.found, result.truncated,
                         true, &result, map);
            break;
        }
        // No body waiting on it (dead, or the errand was cancelled): the answer drops,
        // which is what the game's claim-by-id table does with an unclaimed result.
    }
}

bool MobSim::ask_route(MobBody& body, const VoxelEngine::ChunkMap& map,
                     const farlands::Vec3& feet, const farlands::Vec3& goal,
                     const char* role, int32_t expansions, double max_ms,
                     int32_t node_scale) {
    // The destination is remembered even when the ask is refused, so a route that has to be
    // re-planned later knows where it was going (`walk_to`'s `goal_`/`plan_role_`).
    body.route_goal = goal;
    body.plan_role = role;
    body.has_route_goal = true;
    if (body.route_job != 0 || body.attributes == nullptr) return false;
    ensure_nav(map);
    const float height = body.attributes->height;
    // The planner re-anchors both ends onto their column's surface, so the START has to
    // be the cell the body stands on: at a lip's edge the body's centre is over the hole
    // and a plan asked from that column anchors on the pit floor (`walk_to`).
    const farlands::Vec3 stand = standing_cell(map, feet);
    body.route_from = stand;
    body.has_route_from = true;
    const VoxelEngine::nav::NavNode from{static_cast<int32_t>(std::floor(stand.x)),
                                         static_cast<int32_t>(std::floor(feet.y)),
                                         static_cast<int32_t>(std::floor(stand.z))};
    const VoxelEngine::nav::NavNode to{static_cast<int32_t>(std::floor(goal.x)),
                                       static_cast<int32_t>(std::floor(goal.y)),
                                       static_cast<int32_t>(std::floor(goal.z))};
    if (pool_ != nullptr) {
        // The crowd's shared field first: it answers synchronously when a field is built
        // and this cell is inside it, and empty means "ask your own search". Its answer
        // is the game's `flow` source -- it prints no ASK/PLAN pair.
        const std::vector<VoxelEngine::nav::NavNode> cells =
            nav_->fields->route(*pool_, from, to, kRouteCellCap, height);
        if (!cells.empty()) {
            accept_route(body, role, cells, true, false, false, nullptr, map);
            return true;
        }
        const uint64_t id =
            nav_->paths->submit(*pool_, from, to, expansions, max_ms, height);
        if (id != 0) {
            body.route_trace_job = nav_trace::plan_asked(role, stand, goal, expansions);
            body.route_job = id;
            body.route_role = role;
            body.route_job_tick = body.sim.get_tick_count();
            return true;
        }
        // The admission cap refused: the caller's own clock asks again, nothing traced.
        return false;
    }
    // No pool -- a headless or demo run: the field-less synchronous plan, as before.
    body.route_trace_job = nav_trace::plan_asked(role, stand, goal, expansions);
    std::vector<farlands::Vec3> route;
    const auto start = std::chrono::steady_clock::now();
    const bool planned =
        plan_route(sampler_for(map), feet, goal, height, route, node_scale);
    const double search_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
            .count();
    body.route = std::move(route);
    body.route_at = 0;
    route_answered(body, role, planned && !body.route.empty(), false, true, &body.route,
                   search_ms, 0, "");
    return true;
}

void MobSim::route_clocks(MobBody& body, const VoxelEngine::ChunkMap& map,
                          const farlands::Vec3& feet) {
    if (body.route_at >= body.route.size()) return;
    // Only while STANDING: a body in the air is not at its route's level by
    // definition, and a plan made while falling anchors its start on the ground
    // the fall is headed for. A plan whose next cell is not at this body's level
    // cannot be walked, and asking again from the same cell gets the same answer:
    // a chase re-asks, a stroll drops the goal and stands (`_route_level_ok`).
    if (body.sim.is_on_floor() && !steer::level_ok(body.route[body.route_at], feet)) {
        if (body.has_target) {
            body.replan_pending = true;
            body.giveup.last_reason = "the ground moved (level slip)";
        } else {
            route_drop_traced(body, "the ground moved (level slip)", feet);
            abandon_route(body);
            body.has_route_goal = false;
            body.has_planned_goal = false;
        }
    }
    // The gap to the route's NEXT CELL has to close by more than kStuckProgress a
    // tick or the stuck count runs -- the player gap is not the measure, because a
    // body pressing a wall while the player stands still is not getting closer to
    // anything it walks.
    if (body.route_at < body.route.size()) {
        const farlands::Vec3& wp = body.route[body.route_at];
        const float wgap = std::hypot(wp.x - feet.x, wp.z - feet.z);
        if (body.giveup.best_gap <= 0.0f || wgap < body.giveup.best_gap - kStuckProgress) {
            body.giveup.best_gap = wgap;
            body.giveup.stalled_ticks = 0;
        } else if (++body.giveup.stalled_ticks > kStuckTicks) {
            body.giveup.stalled_ticks = 0;
            body.replan_pending = true;
            body.giveup.replans += 1;
            body.giveup.last_reason = "not getting closer (stuck)";
            steer::stuck_report(body, map, feet);
            std::printf("[v1] route: %s not getting closer, re-planning (gap %.1f)\n",
                        body.name.c_str(), static_cast<double>(body.giveup.best_gap));
            std::fflush(stdout);
        }
    }
    // `needs_replan_`'s ask: a route the walk refused -- blocked, a lost plan, a level
    // slip -- is asked again from the goal it was walking to, on the repath clock. A
    // fight waits its own ticks first; anything else asks on the next one. The budget
    // is the role's own: a chase's escalates, the others ask once at theirs.
    if (body.replan_pending && body.route_job == 0 && body.has_route_goal &&
        body.route_at < body.route.size() &&
        !(body.has_target && body.repath_ticks > 0)) {
        body.replan_pending = false;
        std::uniform_int_distribution<int32_t> repath(kChaseRepathMin, kChaseRepathMax);
        body.repath_ticks = repath(rng_);
        body.giveup.best_gap = 0.0f;
        body.blocked_ticks = 0;
        int32_t expansions = kStrollExpansions;
        double max_ms = kStrollPlanMs;
        int32_t node_scale = 1;
        if (std::strcmp(body.plan_role, "chase") == 0) {
            const int32_t scale = body.chase_search_scale;
            expansions = kChaseExpansions * scale;
            max_ms = kChasePlanMs * scale;
            node_scale = scale;
        } else if (std::strcmp(body.plan_role, "loot") == 0) {
            expansions = kLootExpansions;
            max_ms = kLootPlanMs;
        } else if (std::strcmp(body.plan_role, "flee") == 0) {
            // `run_away` asks with the chase's numbers, un-escalated.
            expansions = kChaseExpansions;
            max_ms = kChasePlanMs;
        }
        ask_route(body, map, feet, body.route_goal, body.plan_role, expansions, max_ms,
                  node_scale);
    }
}

void MobSim::route_answered(MobBody& body, const char* role, bool found, bool truncated,
                            bool traced, const std::vector<farlands::Vec3>* trace_route,
                            double search_ms, int64_t expansions, const char* error) {
    ++route_drained_;
    if (traced) {
        nav_trace::plan_answered(role, trace_route != nullptr ? *trace_route : body.route,
                                 truncated, body.route_trace_job, search_ms, expansions,
                                 error);
    }
    if (std::strcmp(role, "chase") == 0) {
        // The escalating budget (`_take_route`'s chase_ms_): a whole answer spends it back
        // down, an empty or cut-off one doubles it, 1x up to the game's 8x cap.
        body.chase_search_scale = found && !truncated && !body.route.empty()
                                      ? 1
                                      : std::min(body.chase_search_scale * 2, 8);
    } else if (std::strcmp(role, "idle") == 0) {
        // The stroll's answer lands the walk it rolled for; a body that noticed the player
        // or picked up an errand while the job was out keeps that, not the stroll. A cut-off
        // answer is not a stroll at all (`_take_route` re-aims or drops it in accept_route).
        if (found && !truncated && !body.route.empty() && !body.has_target && !body.looting) {
            body.strolling = true;
            body.giveup.replans += 1;
            body.giveup.last_reason = "stroll picked";
            body.idle_ticks = VoxelEngine::mob_stroll::kRestTicks;
            std::printf("[v1] mob: %s strolls %d waypoints toward %.2f,%.2f\n",
                        body.name.c_str(), static_cast<int>(body.route.size()),
                        static_cast<double>(body.route_goal.x),
                        static_cast<double>(body.route_goal.z));
            std::fflush(stdout);
        }
    } else if (std::strcmp(role, "loot") == 0) {
        loot_answered(body);
    }
}

void MobSim::accept_route(MobBody& body, const char* role,
                        const std::vector<VoxelEngine::nav::NavNode>& cells, bool found,
                        bool truncated, bool traced,
                        const VoxelEngine::nav::PathResult* result,
                        const VoxelEngine::ChunkMap& map) {
    // The cells already stood in are skipped by COLUMN, not by a radius to their
    // middles: the body's own and the cell the plan was anchored on (`_take_route`).
    const farlands::Vec3 feet = body.sim.get_position();
    const bool replaced = body.route_at < body.route.size();
    const int32_t own_x = static_cast<int32_t>(std::floor(feet.x));
    const int32_t own_z = static_cast<int32_t>(std::floor(feet.z));
    const int32_t stand_x =
        body.has_route_from ? static_cast<int32_t>(std::floor(body.route_from.x)) : own_x;
    const int32_t stand_z =
        body.has_route_from ? static_cast<int32_t>(std::floor(body.route_from.z)) : own_z;
    std::vector<VoxelEngine::nav::NavNode> walked;
    walked.reserve(cells.size());
    for (const VoxelEngine::nav::NavNode& cell : cells) {
        if (walked.empty() &&
            ((cell.x == own_x && cell.z == own_z) ||
             (cell.x == stand_x && cell.z == stand_z))) {
            continue;
        }
        walked.push_back(cell);
    }
    // The trace prints the answer as it came back, before the head-skip.
    std::vector<farlands::Vec3> raw;
    cells_to_waypoints(cells, raw);
    cells_to_waypoints(walked, body.route);
    body.route_at = 0;
    route_answered(body, role, found, truncated, traced, &raw,
                   result != nullptr ? result->search_ms : 0.0,
                   result != nullptr ? static_cast<int64_t>(result->stats.expansions) : 0,
                   result != nullptr ? result->error.c_str() : "");
    // The answer reads the ask's trace number, so the ids clear only after it lands.
    body.route_job = 0;
    body.route_role = "";
    body.route_trace_job = 0;
    // A cut-off answer for a STROLL is not walked at all: the point the roll aimed at is
    // above the feet, which in a pit is the hillside. The first cut-off re-aims the roll at
    // the body's OWN level; the second gives the goal up and stands (`_take_route`).
    if (truncated && std::strcmp(role, "idle") == 0 && !body.has_target) {
        body.route.clear();
        body.route_at = 0;
        if (!body.stroll_reaimed) {
            body.stroll_reaimed = true;
            body.giveup.last_reason = "the cut-off answer is re-aimed at its own level";
            route_drop_traced(body, body.giveup.last_reason, feet);
            const double angle =
                std::uniform_real_distribution<double>(-3.14159265, 3.14159265)(rng_);
            const VoxelEngine::mob_stroll::Goal goal =
                VoxelEngine::mob_stroll::pick(feet.x, feet.z, angle, 4.0);
            const farlands::Vec3 stand{static_cast<float>(goal.x), feet.y,
                                       static_cast<float>(goal.z)};
            body.strolling = false;
            if (!ask_route(body, map, feet, stand, "idle", kStrollExpansions, kStrollPlanMs,
                           1)) {
                body.idle_ticks = kFailedRetryTicks;
            }
        } else {
            body.giveup.last_reason = "the cut-off answer survived the re-aim";
            route_drop_traced(body, body.giveup.last_reason, feet);
            body.has_route_goal = false;
            body.has_planned_goal = false;
            body.idle_ticks = kFailedRetryTicks;
        }
        return;
    }
    // A route that OPENS with a rise this body has already failed to climb is the
    // same answer to the same question, so it is dropped rather than pressed at
    // again. The refusal expires, so a world that changed under it is not refused
    // forever.
    if (!body.route.empty() && body.has_refused_head &&
        body.route.front() == body.refused_head &&
        body.sim.get_tick_count() < body.refused_until) {
        route_drop_traced(body, "the same rise came back", feet);
        body.route.clear();
        body.route_at = 0;
        body.idle_ticks = kFailedRetryTicks;
        return;
    }
    // A route that goes NOWHERE is not a stroll: look again soon rather than
    // standing for the whole idle wait on a column that turned out unreachable.
    if (body.route.empty()) {
        body.idle_ticks = kFailedRetryTicks;
        return;
    }
    // Every accepted chase route is traced -- the field's silent answers included -- so a
    // body whose head flip-flops between answers shows as TAKE lines with `replaced`.
    if (std::strcmp(role, "chase") == 0) {
        nav_trace::route_taken(body.name.c_str(), body.uid, body.route, replaced);
    }
    body.giveup.best_gap = 0.0f;
    body.giveup.stalled_ticks = 0;
}

} // namespace detail
} // namespace vk1
