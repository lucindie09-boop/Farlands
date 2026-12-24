// V1's mob flee: the run-away's plan and wish (`run_away` and `_update_enemy`'s flee
// branch in goblin_think.cpp / goblin_ground.cpp). Split out of vk_mob_fight.cpp when
// that file reached the line cap.

#include "src/client/mobs/vk_mobs.hpp"

#include "core/mob_stroll.hpp"
#include "src/client/mobs/vk_mob_route.hpp"
#include "src/client/mobs/vk_mob_steer.hpp"
#include "src/client/mobs/vk_mob_steer_internal.hpp"

#include <cmath>
#include <random>

namespace vk1 {
namespace detail {
namespace {

} // namespace

void MobSim::flee_wish(MobBody& body, const VoxelEngine::ChunkMap& map,
                       const farlands::Vec3& feet, const farlands::Vec3& enemy_at,
                       float flat, bool mob_wet, bool was_fleeing) {
    // The run-away's entry drops the chase's plan (`_update_enemy`'s flee branch);
    // the transition is the flag's edge, not the wish's.
    if (!was_fleeing) {
        body.repath_ticks = 0;
        abandon_route(body);
    }
    // The sprint is a ROUTE when the planner answers one -- aimed kFleeRadius off along
    // the away line with its scatter, snapped to ground the stand scan can find -- and
    // the plain away wish when it does not. Re-planned on the chase's own repath clock,
    // and kept while the last aim still answers the player it ran from.
    if (body.repath_ticks > 0) --body.repath_ticks;
    const bool flee_route = body.route_at < body.route.size();
    double aim_moved = 1e30;
    if (body.has_planned_goal) {
        const double dx = static_cast<double>(enemy_at.x) - body.planned_goal.x;
        const double dy = static_cast<double>(enemy_at.y) - body.planned_goal.y;
        const double dz = static_cast<double>(enemy_at.z) - body.planned_goal.z;
        aim_moved = std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    if (body.repath_ticks <= 0 && body.route_job == 0 && !(flee_route && aim_moved < 1.0)) {
        std::uniform_int_distribution<int32_t> repath(kChaseRepathMin, kChaseRepathMax);
        body.repath_ticks = repath(rng_);
        std::uniform_real_distribution<float> scatter(-0.45f, 0.45f);
        body.flee_angle = scatter(rng_);
        double ax = 0.0;
        double az = 0.0;
        if (flat > 1e-4) {
            ax = static_cast<double>(feet.x - enemy_at.x) / flat;
            az = static_cast<double>(feet.z - enemy_at.z) / flat;
        } else {
            // On top of it: any away is as good as another.
            const double angle = std::uniform_real_distribution<double>(0.0, 6.2831853)(rng_);
            ax = std::cos(angle);
            az = std::sin(angle);
        }
        const double c = std::cos(static_cast<double>(body.flee_angle));
        const double s = std::sin(static_cast<double>(body.flee_angle));
        const double rx = ax * c + az * s;
        const double rz = -ax * s + az * c;
        farlands::Vec3 aim{
            feet.x + static_cast<float>(rx * kFleeRadius),
            feet.y + static_cast<float>(kStrollUp),
            feet.z + static_cast<float>(rz * kFleeRadius)};
        const steer::CollisionResolver r = steer::resolver_for(map);
        const farlands::Vec3 stand =
            steer::stand_over(static_cast<int32_t>(std::floor(aim.x)),
                              static_cast<int32_t>(std::floor(aim.z)),
                              static_cast<double>(feet.y), r);
        if (!steer::zero(stand)) aim = stand;
        body.planned_goal = aim;
        body.has_planned_goal = true;
        ask_route(body, map, feet, aim, "flee", kChaseExpansions, kChasePlanMs, 1);
    }
    // The wish: a route -- or the water it is in -- is the steer's; with neither,
    // the plain away line, which carries no scatter (`step_at`'s flee mirror).
    if (mob_wet || body.route_at < body.route.size()) {
        SteerContext ctx;
        steer_route(body, map, feet, &ctx);
    } else if (flat > 1e-4f) {
        body.wish = farlands::Vec3{static_cast<float>((feet.x - enemy_at.x) / flat), 0.0f,
                                   static_cast<float>((feet.z - enemy_at.z) / flat)};
    }
}

} // namespace detail
} // namespace vk1
