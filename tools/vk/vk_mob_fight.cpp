// V1's mob fight: the 20 Hz decision, the sight line, the swing and the death. See vk_mobs.hpp.
//
// Split out of vk_mobs.cpp when that file reached the line cap, along the responsibility the
// split should follow: vk_mobs.cpp owns the body in the world (its data, its spawn, its walk and
// its parts), and this file owns the fight the body is in -- what it notices, what it swings at,
// what a player's swing takes off it, and the loot its death rolls.

#include "tools/vk/vk_mobs.hpp"

#include "tools/vk/vk_items.hpp"

#include <cstring>

#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include "core/loot_table.hpp"
#include "core/mob_behavior.hpp"
#include "core/mob_equipment.hpp"
#include "core/mob_loot.hpp"
#include "core/mob_stroll.hpp"
#include "core/mob_swim.hpp"
#include "engine/player_damage.hpp"
#include "tools/vk/vk_mob_route.hpp"
#include "tools/vk/vk_nav_trace.hpp"
#include "tools/vk/vk_items.hpp"
#include "tools/vk/vk_player.hpp"
#include "tools/vk/vk_scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

farlands::Vec3 sub(const farlands::Vec3& a, const farlands::Vec3& b) {
    return farlands::Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
}

// A body's eye: its own height, a little below the top of its head, which is the point the
// goblin node asks its sight question from.
farlands::Vec3 body_eye(const farlands::Vec3& feet, float height) {
    return farlands::Vec3{feet.x, feet.y + height * 0.9f, feet.z};
}

// Is the straight line between two points clear of blocks? The game's own sight question is a
// ray through its world once a tick; this samples the same line at a quarter block, which is
// below the size of the cell and near enough for a body that is one block wide.
bool clear_line(const VoxelEngine::ChunkMap& map, const farlands::Vec3& from,
                const farlands::Vec3& to) {
    const farlands::Vec3 span = sub(to, from);
    const float length = std::sqrt(span.x * span.x + span.y * span.y + span.z * span.z);
    const int32_t steps = static_cast<int32_t>(length / 0.25f) + 1;
    for (int32_t i = 1; i < steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        const int32_t x = static_cast<int32_t>(std::floor(from.x + span.x * t));
        const int32_t y = static_cast<int32_t>(std::floor(from.y + span.y * t));
        const int32_t z = static_cast<int32_t>(std::floor(from.z + span.z * t));
        if (y < 0 || y >= VoxelEngine::WORLD_HEIGHT_Y) continue;
        if (static_cast<VoxelEngine::BlockID>(map.get_block_world(x, y, z)) !=
            VoxelEngine::BlockIDs::AIR) {
            return false;
        }
    }
    return true;
}

// Whether a world point stands in a liquid cell -- the game's `sim_.is_liquid_at` for the
// chase's wet-target rule, asked through the block table's own `is_liquid`.
bool in_liquid(const VoxelEngine::ChunkMap& map, const farlands::Vec3& at) {
    const int32_t x = static_cast<int32_t>(std::floor(at.x));
    const int32_t y = static_cast<int32_t>(std::floor(at.y));
    const int32_t z = static_cast<int32_t>(std::floor(at.z));
    if (y < 0 || y >= VoxelEngine::WORLD_HEIGHT_Y) return false;
    return VoxelEngine::BlockRegistry::get_instance()
        .get_block(static_cast<VoxelEngine::BlockID>(map.get_block_world(x, y, z)))
        .is_liquid();
}

} // namespace

void Mobs::step_body(Body& body, const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye,
                     const farlands::Vec3& wish, PlayerBody* player, ItemDrops& drops) {
    if (body.dead) return;
    const VoxelEngine::MobAttributes& attributes = *body.attributes;
    const VoxelEngine::BehaviorProfile* profile =
        VoxelEngine::BehaviorRegistry::get_instance().for_mob(body.name);
    if (profile == nullptr) return;

    const farlands::Vec3 feet = body.sim.get_position();
    // Water first: the stroke is the jump control (`goblin_move.cpp:76-79`), and every walking
    // clock is reset there because a swimmer is never on the ground. The heading is left to the
    // route below.
    VoxelEngine::mob_swim::Query wet;
    wet.in_liquid = body.sim.is_in_water();
    wet.on_ground = body.sim.is_on_floor();
    const VoxelEngine::mob_swim::Action swim = VoxelEngine::mob_swim::decide(wet);
    if (swim.stroke) {
        body.sim.queue_jump();
        if (!body.swim_reported) {
            body.swim_reported = true;
            std::printf("[v1] mob: %s swimming at %.2f,%.2f,%.2f\n", body.name.c_str(),
                        static_cast<double>(feet.x), static_cast<double>(feet.y),
                        static_cast<double>(feet.z));
            std::fflush(stdout);
        }
    } else {
        body.swim_reported = false;
    }
    const farlands::Vec3 head = body_eye(feet, attributes.height);
    const farlands::Vec3 span = sub(eye, head);
    const float gap = std::sqrt(span.x * span.x + span.y * span.y + span.z * span.z);
    // `sees` only feeds decisions inside the profile's own sight ranges -- the
    // reach, the close-press gap, the aggro ring -- so past the widest of them
    // the flag is never read and the ray, one block lookup per quarter block of
    // gap, is skipped. At 150 blocks it was ~600 lookups a body a tick.
    const float sight_range = std::max({profile->reach + profile->reach_slack,
                                        profile->close_gap, profile->aggro_range});
    const bool sees = gap <= sight_range && clear_line(map, head, eye);

    // The chase's water rule (`goblin_think.cpp`'s `wet_target_`): a target standing in liquid
    // is a cell a route cannot answer -- the goal anchors on dry ground -- so the body wades
    // and swims straight at it instead, and a plan is not asked while either side is wet. A
    // body IN the water keeps its route for the swim; on dry land the route is dropped.
    const bool mob_wet = body.sim.is_in_water();
    const bool target_wet =
        player != nullptr && in_liquid(map, player->position());

    // The route, when the fight is not already in reach: the game's own clocks
    // (`goblin_think.cpp`). The gap has to close by more than kStuckProgress a tick or the
    // stuck count runs; past kStuckTicks the body asks for a new plan -- which itself waits a
    // random kChaseRepathMin..kChaseRepathMax ticks and only when the route is empty or the
    // target moved a block. A body whose plans keep answering empty gets kChaseWaitTicks of
    // patience before `_give_up` ends the fight, checked once the policy has spoken below.
    ++body.fight_tick;
    constexpr float kWaypointReach = 0.55f;
    const bool chasing_now = body.has_target && gap > profile->reach;
    bool force_replan = false;
    if (chasing_now) {
        if (body.giveup.best_gap <= 0.0f || gap < body.giveup.best_gap - kStuckProgress) {
            body.giveup.best_gap = gap;
            body.giveup.stalled_ticks = 0;
        } else if (++body.giveup.stalled_ticks > kStuckTicks) {
            body.giveup.stalled_ticks = 0;
            force_replan = true;
            body.giveup.replans += 1;
            body.giveup.last_reason = "not getting closer (stuck)";
            std::printf("[v1] route: %s not getting closer, re-planning (gap %.1f)\n",
                        body.name.c_str(), static_cast<double>(body.giveup.best_gap));
            std::fflush(stdout);
        }
        if (body.repath_ticks > 0) --body.repath_ticks;
        const bool route_empty = body.route_at >= body.route.size();
        double moved = 1e30;
        if (body.has_planned_goal) {
            const double dx = static_cast<double>(eye.x) - body.planned_goal.x;
            const double dy = static_cast<double>(eye.y) - body.planned_goal.y;
            const double dz = static_cast<double>(eye.z) - body.planned_goal.z;
            moved = std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        // One drain for the whole crowd (`vk_mobs_crowd.cpp`): a plan is a bounded Dijkstra, and
        // a body that cannot get one this frame keeps the route it has and asks again next frame.
        // A wet fight never asks: the answer would anchor on dry ground the target is not on.
        if ((force_replan || route_empty || moved >= 1.0) && body.repath_ticks <= 0 &&
            !(mob_wet || target_wet) && route_budget_left()) {
            std::uniform_int_distribution<int32_t> repath(kChaseRepathMin, kChaseRepathMax);
            body.repath_ticks = repath(rng_);
            body.planned_goal = eye;
            body.has_planned_goal = true;
            body.route.clear();
            body.route_at = 0;
            nav_trace::plan_asked("chase", feet, eye,
                                  kPlanNodeCap * body.chase_search_scale);
            // The escalating budget (`_take_route`'s chase_ms_): a whole answer spends it back
            // down, an empty or cut-off one doubles it, 1x up to the game's 8x cap.
            const bool planned = plan_route(sampler_for(map), feet, eye, attributes.height,
                                            body.route, body.chase_search_scale);
            nav_trace::plan_answered("chase", body.route);
            if (planned && !body.route.empty()) {
                body.chase_search_scale = 1;
            } else {
                body.chase_search_scale = std::min(body.chase_search_scale * 2, 8);
            }
            body.giveup.replans += 1;
            body.giveup.last_reason = "target moved";
        }
    } else {
        // Not chasing is a new attempt next time: the clock starts from wherever the body is.
        body.giveup.best_gap = 0.0f;
        body.giveup.stalled_ticks = 0;
        body.has_planned_goal = false;
        body.chase_wait_ticks = 0;
    }
    while (body.route_at < body.route.size()) {
        const farlands::Vec3& next = body.route[body.route_at];
        // A waypoint is eaten only when the body is at it in height too: one it never climbed to
        // is a step it still has to take, and eating it on the flat distance alone would drop the
        // climb from the route.
        if (std::hypot(next.x - feet.x, next.z - feet.z) < kWaypointReach &&
            feet.y + 0.6f >= next.y) {
            ++body.route_at;
            continue;
        }
        break;
    }

    // The world's questions, asked here; the body's own health and clock are read from `fight`
    // inside the loop, so this frame cannot hand the policy the wrong health.
    VoxelEngine::BehaviorState state;
    state.has_target = body.has_target;
    state.sees = sees;
    state.gap = gap;
    state.away = std::hypot(eye.x - feet.x, eye.z - feet.z);
    state.dy = std::fabs(eye.y - feet.y);
    state.anger_ticks = body.anger_ticks;
    state.was_in_reach = body.fight.was_in_reach;
    state.wet = swim.stroke;
    state.has_route = body.route_at < body.route.size();

    // Notice: only a body whose profile HUNTS takes the player it can see. `hunts` is the
    // acquisition half of the rule (`mob_behavior.hpp`), and it is off for a goblin: a goblin
    // fights back and answers a pack's shout, but it does not pick a fight on sight. Without
    // this test every body in the file was hostile, which is what made the goblins attack.
    // The sight ray costs, so a body with no target asks every kHuntScanTicks (half a second),
    // not every tick (`goblin_think.cpp`'s hunt_scan_ticks_).
    if (!body.has_target && profile->hunts) {
        if (body.hunt_scan_ticks > 0) {
            --body.hunt_scan_ticks;
        } else {
            body.hunt_scan_ticks = kHuntScanTicks;
            if (sees && gap <= profile->aggro_range) {
                body.has_target = true;
                state.has_target = true;
                // A stroll or a loot errand is not a fight: `_cancel_loot` drops the route and
                // any item still being looked at.
                cancel_loot(body, drops);
                body.strolling = false;
                std::uniform_int_distribution<int32_t> anger(attributes.anger_min_ticks,
                                                             attributes.anger_max_ticks);
                body.anger_ticks = anger(rng_);
                std::printf("[v1] mob: %s noticed the player at %.2f blocks, anger %d ticks\n",
                            body.name.c_str(), static_cast<double>(gap), body.anger_ticks);
                std::fflush(stdout);
            }
        }
    }

    const VoxelEngine::mob_loop::Step step =
        VoxelEngine::mob_loop::step(*profile, attributes, state, body.fight);
    if (step.hit && player != nullptr) {
        // The game's own receiving entry (`take_mob_hit`): the health chain, and the shove away
        // from the attacker. Sending only `hurt` gave the player no knockback at all.
        player->mob_hit(step.hit_damage, feet);
        std::printf("[v1] mob: %s hits the player for %.1f, the player has %.1f\n",
                    body.name.c_str(), static_cast<double>(step.hit_damage),
                    static_cast<double>(player->health()));
        std::fflush(stdout);
    }
    if (step.give_up || body.fight.dead) body.has_target = false;
    // `_give_up`'s patience: plans that keep answering empty get sixty ticks before the fight
    // ends -- the target, the anger and the route all go together. A pressing body and one
    // still in water are walking, not waiting (`goblin_think.cpp`'s chase_wait_ticks_).
    if (body.has_target && body.route_at >= body.route.size() && !step.press && !swim.stroke) {
        if (++body.chase_wait_ticks > kChaseWaitTicks) {
            body.has_target = false;
            body.anger_ticks = 0;
            body.route.clear();
            body.route_at = 0;
            body.has_planned_goal = false;
            body.repath_ticks = 0;
            body.giveup.gave_up += 1;
            body.giveup.last_reason = "chase patience spent";
            nav_trace::route_dropped("chase patience spent", feet, 0);
            std::printf("[v1] mob: %s gave up the chase after %d ticks with no route\n",
                        body.name.c_str(), body.chase_wait_ticks);
            std::fflush(stdout);
        }
    } else {
        body.chase_wait_ticks = 0;
    }
    if (body.anger_ticks > 0) --body.anger_ticks;
    // The receiver's own clock, one tick at a time: the hurt window a punch opens and the armour's
    // arithmetic both live in `core/mob_hurt.hpp`.
    VoxelEngine::mob_hurt::tick(body.hurt_window);

    // The idle stroll (`goblin_think.cpp:101-107`): a grounded body with no target, no route, no
    // errand and nothing being looked at rolls 1 in 120 a tick for a walk 4 blocks off, and
    // plans it with the same field the chase uses. Off the fight only; the game's own policy
    // says which bodies wander.
    if (!step.chase && !step.flee && !step.press && !swim.stroke && !body.looting &&
        body.inspect_ticks <= 0) {
        if (body.idle_ticks > 0) --body.idle_ticks;
        {
            VoxelEngine::mob_stroll::Query idle;
            idle.wander = VoxelEngine::BehaviorPolicy::idle(*profile).wander;
            idle.has_target = body.has_target;
            idle.has_route = body.route_at < body.route.size();
            idle.on_ground = body.sim.is_on_floor();
            idle.idle_ticks = body.idle_ticks;
            idle.ticks = 1;
            idle.roll = std::uniform_real_distribution<double>(0.0, 1.0)(rng_);
            if (VoxelEngine::mob_stroll::due(idle)) {
                const double angle =
                    std::uniform_real_distribution<double>(-3.14159265, 3.14159265)(rng_);
                const VoxelEngine::mob_stroll::Goal goal =
                    VoxelEngine::mob_stroll::pick(feet.x, feet.z, angle, 4.0);
                const farlands::Vec3 stand{static_cast<float>(goal.x), feet.y,
                                           static_cast<float>(goal.z)};
                body.route.clear();
                body.route_at = 0;
                body.strolling = false;
                nav_trace::plan_asked("idle", feet, stand, kPlanNodeCap);
                const bool planned =
                    plan_route(sampler_for(map), feet, stand, attributes.height, body.route);
                nav_trace::plan_answered("idle", body.route);
                if (planned) {
                    body.strolling = true;
                    body.giveup.replans += 1;
                    body.giveup.last_reason = "stroll picked";
                    body.idle_ticks = VoxelEngine::mob_stroll::kRestTicks;
                    std::printf("[v1] mob: %s strolls %d waypoints toward %.2f,%.2f\n",
                                body.name.c_str(), static_cast<int>(body.route.size()),
                                static_cast<double>(stand.x), static_cast<double>(stand.z));
                    std::fflush(stdout);
                }
            }
        }
    }
    if (body.strolling && body.route_at >= body.route.size()) body.strolling = false;

    // The wish its decision asks for: along the route, at the player, away from it, or the idle
    // stroll V1 has always walked. Flat, because the sim owns falling and climbing.
    body.wish = wish;
    body.state = "wandering";
    const float flat = std::hypot(eye.x - feet.x, eye.z - feet.z);
    // The wet chase (`_update_enemy`'s liquid branch): straight at the target, the route kept
    // for the swim while the body is in water and dropped on dry land with a wet target.
    const bool wet_chase = step.chase && (mob_wet || target_wet);
    if (wet_chase && target_wet && !mob_wet) {
        body.route.clear();
        body.route_at = 0;
    }
    const bool routed =
        !wet_chase && (step.chase || body.strolling || body.looting) &&
        body.route_at < body.route.size();
    if (wet_chase) {
        if (flat > 1e-4f) {
            body.wish = farlands::Vec3{(eye.x - feet.x) / flat, 0.0f,
                                       (eye.z - feet.z) / flat};
        }
    } else if (routed) {
        // The planner's own waypoint, which is the one cell it says leads to the player.
        const farlands::Vec3& next = body.route[body.route_at];
        const float dx = next.x - feet.x;
        const float dz = next.z - feet.z;
        const float length = std::hypot(dx, dz);
        if (length > 1e-4f) body.wish = farlands::Vec3{dx / length, 0.0f, dz / length};
    } else if (step.flee && flat > 1e-4f) {
        // `run_away`: away from the player with a scatter, re-picked on the chase's own repath
        // clock rather than every tick, so the sprint answers a following player instead of
        // jittering.
        if (!chasing_now) {
            if (body.repath_ticks > 0) --body.repath_ticks;
            if (body.repath_ticks <= 0) {
                std::uniform_int_distribution<int32_t> repath(kChaseRepathMin, kChaseRepathMax);
                body.repath_ticks = repath(rng_);
                std::uniform_real_distribution<float> scatter(-0.45f, 0.45f);
                body.flee_angle = scatter(rng_);
            }
        }
        const double ax = static_cast<double>(feet.x - eye.x) / flat;
        const double az = static_cast<double>(feet.z - eye.z) / flat;
        const double c = std::cos(static_cast<double>(body.flee_angle));
        const double s = std::sin(static_cast<double>(body.flee_angle));
        body.wish = farlands::Vec3{static_cast<float>(ax * c + az * s), 0.0f,
                                   static_cast<float>(-ax * s + az * c)};
    } else if (step.chase && flat > 1e-4f) {
        // In reach, or no route to walk: straight at the player.
        body.wish = farlands::Vec3{(eye.x - feet.x) / flat, 0.0f, (eye.z - feet.z) / flat};
    }
    if (step.flee) body.state = "fleeing";
    if (step.chase) body.state = routed ? "routed" : "chasing";
    if (body.strolling && !step.chase) body.state = "strolling";
    if (swim.stroke) body.state = "swimming";
    if (step.press) body.state = "pressing";

    // The loot errand (`goblin_loot.cpp`): the scan, the walk to the pile it named, the take,
    // the look and the keep/throw -- `loot_errand` owns all of it, and its wish overrides the
    // one computed above, exactly as the old inline block did.
    loot_errand(body, map, feet, step, drops);

    if (!body.fight.dead) return;
    finish_death(body, drops);
}



} // namespace detail
} // namespace vk1
