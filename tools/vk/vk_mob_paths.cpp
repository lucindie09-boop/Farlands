// V1's mob route plumbing: the worker planner's frame-side half. See vk_mobs.hpp.
//
// The shape is the game's own (`goblin_plan.cpp` + `nav_route_cache.cpp`): `PathService`
// runs the A* + string-pull on a worker and `poll` hands the finished `PathResult`s back
// once a frame; `NavFieldService` answers a crowd from one shared field built on the same
// pool; a body whose ask got no synchronous answer carries the job id until the result
// lands, and the route is replaced THEN -- never cleared at ask time, which would read
// as "arrived".

#include "tools/vk/vk_mobs.hpp"

#include "tools/vk/vk_mob_route.hpp"
#include "tools/vk/vk_nav_trace.hpp"

#include "core/mob_stroll.hpp"
#include "pathfinding/nav_field_service.hpp"
#include "pathfinding/nav_types.hpp"
#include "pathfinding/path_service.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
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
            accept_route(*body, body->route_role, cells, result.found, result.truncated);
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
    if (body.route_job != 0 || body.attributes == nullptr) return false;
    ensure_nav(map);
    const float height = body.attributes->height;
    const VoxelEngine::nav::NavNode from{static_cast<int32_t>(std::floor(feet.x)),
                                         static_cast<int32_t>(std::floor(feet.y)),
                                         static_cast<int32_t>(std::floor(feet.z))};
    const VoxelEngine::nav::NavNode to{static_cast<int32_t>(std::floor(goal.x)),
                                       static_cast<int32_t>(std::floor(goal.y)),
                                       static_cast<int32_t>(std::floor(goal.z))};
    body.route_goal = goal;
    if (pool_ != nullptr) {
        // The crowd's shared field first: it answers synchronously when a field is built
        // and this cell is inside it, and empty means "ask your own search".
        const std::vector<VoxelEngine::nav::NavNode> cells =
            nav_->fields->route(*pool_, from, to, kRouteCellCap, height);
        if (!cells.empty()) {
            body.route_trace_job = nav_trace::plan_asked(role, feet, goal, expansions);
            accept_route(body, role, cells, true, false);
            return true;
        }
        const uint64_t id =
            nav_->paths->submit(*pool_, from, to, expansions, max_ms, height);
        if (id != 0) {
            body.route_trace_job = nav_trace::plan_asked(role, feet, goal, expansions);
            body.route_job = id;
            body.route_role = role;
            return true;
        }
        // The admission cap refused: the caller's own clock asks again, nothing traced.
        return false;
    }
    // No pool -- a headless or demo run: the field-less synchronous plan, as before.
    body.route_trace_job = nav_trace::plan_asked(role, feet, goal, expansions);
    std::vector<farlands::Vec3> route;
    const bool planned =
        plan_route(sampler_for(map), feet, goal, height, route, node_scale);
    body.route = std::move(route);
    body.route_at = 0;
    route_answered(body, role, planned && !body.route.empty(), false);
    return true;
}

void MobSim::route_answered(MobBody& body, const char* role, bool found, bool truncated) {
    ++route_drained_;
    nav_trace::plan_answered(role, body.route, truncated, body.route_trace_job);
    if (std::strcmp(role, "chase") == 0) {
        // The escalating budget (`_take_route`'s chase_ms_): a whole answer spends it back
        // down, an empty or cut-off one doubles it, 1x up to the game's 8x cap.
        body.chase_search_scale = found && !truncated && !body.route.empty()
                                      ? 1
                                      : std::min(body.chase_search_scale * 2, 8);
    } else if (std::strcmp(role, "idle") == 0) {
        // The stroll's answer lands the walk it rolled for; a body that noticed the player
        // or picked up an errand while the job was out keeps that, not the stroll.
        if (found && !body.route.empty() && !body.has_target && !body.looting) {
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
                        bool truncated) {
    cells_to_waypoints(cells, body.route);
    body.route_at = 0;
    // The answer reads the ask's trace number, so the ids clear only after it lands.
    route_answered(body, role, found, truncated);
    body.route_job = 0;
    body.route_role = "";
    body.route_trace_job = 0;
}

} // namespace detail
} // namespace vk1
