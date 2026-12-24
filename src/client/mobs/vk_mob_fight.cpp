// V1's mob fight: the 20 Hz decision, the sight line, the swing and the death. See vk_mobs.hpp.
//
// Split out of vk_mobs.cpp when that file reached the line cap, along the responsibility the
// split should follow: vk_mobs.cpp owns the body in the world (its data, its spawn, its walk and
// its parts), and this file owns the fight the body is in -- what it notices, what it swings at,
// what a player's swing takes off it, and the loot its death rolls.

#include "src/client/mobs/vk_mobs.hpp"

#include "src/client/render/vk_items.hpp"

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
#include "src/client/mobs/vk_mob_route.hpp"
#include "src/client/mobs/vk_mob_steer.hpp"
#include "src/client/mobs/vk_mob_steer_internal.hpp"
#include "src/client/mobs/vk_nav_trace.hpp"
#include "src/client/render/vk_items.hpp"
#include "src/client/player/vk_player.hpp"
#include "src/client/render/vk_scene.hpp"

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

// Is the straight line between two points clear of blocks? The game's own sight question is the
// picking ray, which hits collision shapes -- tall grass and torch flames do not block it. This
// samples the same line at a quarter block and asks the block table's own `stops_bodies`, the
// predicate a body cannot occupy, which is what the ray's shapes amount to.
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
        const VoxelEngine::BlockID id =
            static_cast<VoxelEngine::BlockID>(map.get_block_world(x, y, z));
        if (VoxelEngine::BlockRegistry::get_instance().get_block(id).stops_bodies()) {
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

// The route's own clocks, for EVERY role (`_advance_ticks`' route branch in the game): the
// level slip, the gap that has to close, and the persistent re-ask a refused route is owed.
// They count for a stroll and a loot errand exactly as they do for a chase.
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

void MobSim::step_body(MobBody& body, const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye,
                     const farlands::Vec3& wish, PlayerBody* player, ItemDrops& drops) {
    if (body.dead) return;
    const VoxelEngine::MobAttributes& attributes = *body.attributes;
    const VoxelEngine::BehaviorProfile* profile =
        VoxelEngine::BehaviorRegistry::get_instance().for_mob(body.name);
    if (profile == nullptr) return;

    // A plan that never came back is a body that never asks again, because every
    // re-ask waits on `route_job == 0`. The job is forgotten and a new plan is owed
    // (`expire_plan`, `goblin_plan.cpp`); the ask itself happens on the normal clocks.
    if (body.route_job != 0) {
        const uint64_t now = body.sim.get_tick_count();
        if (now - body.route_job_tick > kPlanTimeoutTicks) {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "PLAN lost after %llu ticks (job=%llu)",
                          static_cast<unsigned long long>(now - body.route_job_tick),
                          static_cast<unsigned long long>(body.route_job));
            nav_trace::say(buf);
            body.route_job = 0;
            body.route_role = "";
            body.route_trace_job = 0;
            body.replan_pending = true;
            body.giveup.last_reason = "the plan never came back";
        }
    }

    const farlands::Vec3 feet = body.sim.get_position();
    // The target is the player's FEET -- the game's `enemy_at` is the node's global
    // position, which is the feet. The route goal, the gap, `dy`, the flee and the
    // moved-check all measure from it; only the sight ray ends at the eye, which
    // `sees` lifts to `enemy_at + kPlayerEyeHeight` on its own.
    const farlands::Vec3 target = player != nullptr ? player->position() : eye;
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
    const farlands::Vec3 span = sub(target, feet);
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
    // (`goblin_think.cpp`). The gap to the route's NEXT CELL has to close by more
    // than kStuckProgress a tick or the stuck count runs -- the player gap is not
    // the measure, because a body pressing a wall while the player stands still
    // is not getting closer to anything it walks. Past kStuckTicks the body asks
    // for a new plan -- which itself waits a random kChaseRepathMin..kChaseRepathMax
    // ticks and only when the route is empty, the target moved a block, or a clock
    // above asked. A body whose plans keep answering empty gets kChaseWaitTicks of
    // patience before `_give_up` ends the fight, checked once the policy has spoken below.
    ++body.fight_tick;
    // A run-away is not a chase: the flee branch owns the repath clock while `fleeing_` is
    // set, the way `_update_enemy` returns before the chase's clocks ever read it.
    const bool chasing_now =
        body.has_target && gap > profile->reach && !body.fleeing;
    route_clocks(body, map, feet);

    // The chase's own clocks (`goblin_think.cpp`): the re-plan delay, the target-moved
    // check and the escalating budget. One ask at a time per body (`vk_mob_paths.cpp`):
    // the shared field answers on the spot, a worker job lands on a later frame, and the
    // route is replaced THEN -- the old one is walked while the answer is out. A wet
    // fight never asks: the answer would anchor on dry ground the target is not on.
    if (chasing_now) {
        if (body.repath_ticks > 0) --body.repath_ticks;
        const bool route_empty = body.route_at >= body.route.size();
        double moved = 1e30;
        if (body.has_planned_goal) {
            const double dx = static_cast<double>(target.x) - body.planned_goal.x;
            const double dy = static_cast<double>(target.y) - body.planned_goal.y;
            const double dz = static_cast<double>(target.z) - body.planned_goal.z;
            moved = std::sqrt(dx * dx + dy * dy + dz * dz);
        }
        if ((route_empty || moved >= 1.0) && body.repath_ticks <= 0 &&
            body.route_job == 0 && !(mob_wet || target_wet)) {
            std::uniform_int_distribution<int32_t> repath(kChaseRepathMin, kChaseRepathMax);
            body.repath_ticks = repath(rng_);
            body.planned_goal = target;
            body.has_planned_goal = true;
            // The escalating budget (`_take_route`'s chase_ms_): expansions and milliseconds
            // climb together on chase_search_scale, 1x up to the game's 8x cap, and the
            // answer spends it back down (`route_answered`).
            const int32_t scale = body.chase_search_scale;
            if (ask_route(body, map, feet, target, "chase", kChaseExpansions * scale,
                          kChasePlanMs * scale, scale)) {
                body.giveup.replans += 1;
                body.giveup.last_reason = "target moved";
            }
        }
    } else {
        // Not chasing is a new attempt next time: the chase's own clocks start from
        // wherever the body is. The route's clocks above keep running -- they belong to
        // the route, not the fight; a run-away keeps its aim for the same reason.
        if (!body.fleeing) body.has_planned_goal = false;
        body.chase_wait_ticks = 0;
    }

    // The world's questions, asked here; the body's own health and clock are read from `fight`
    // inside the loop, so this frame cannot hand the policy the wrong health.
    VoxelEngine::BehaviorState state;
    state.has_target = body.has_target;
    state.sees = sees;
    state.gap = gap;
    state.away = std::hypot(target.x - feet.x, target.z - feet.z);
    state.dy = target.y - feet.y;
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
        if (body.hunt_sight_ticks > 0) --body.hunt_sight_ticks;
        if (body.hunt_scan_ticks > 0) {
            --body.hunt_scan_ticks;
        } else {
            body.hunt_scan_ticks = kHuntScanTicks;
            if (gap <= profile->aggro_range && !sees && body.hunt_sight_ticks <= 0) {
                body.hunt_sight_ticks = 240;
                char buf[192];
                std::snprintf(buf, sizeof(buf),
                              "HUNT %s in range gap=%.1f but no sight at %.2f,%.2f,%.2f",
                              body.name.c_str(), static_cast<double>(gap),
                              static_cast<double>(feet.x), static_cast<double>(feet.y),
                              static_cast<double>(feet.z));
                nav_trace::say(buf);
            }
            if (sees && gap <= profile->aggro_range) {
                body.has_target = true;
                state.has_target = true;
                // A stroll or a loot errand is not a fight: `_cancel_loot` drops the route and
                // any item still being looked at.
                cancel_loot(body, drops);
                body.strolling = false;
                state.has_route = body.route_at < body.route.size();
                std::uniform_int_distribution<int32_t> anger(attributes.anger_min_ticks,
                                                             attributes.anger_max_ticks);
                body.anger_ticks = anger(rng_);
                // `state` was snapshotted before the roll: without this the policy reads the
                // stale zero and gives the fight up on the tick it was taken (`anger_ticks <= 0`).
                state.anger_ticks = body.anger_ticks;
                std::printf("[v1] mob: %s noticed the player at %.2f blocks, anger %d ticks\n",
                            body.name.c_str(), static_cast<double>(gap), body.anger_ticks);
                char buf[192];
                std::snprintf(buf, sizeof(buf),
                              "HUNT %s noticed the player gap=%.1f at %.2f,%.2f,%.2f",
                              body.name.c_str(), static_cast<double>(gap),
                              static_cast<double>(feet.x), static_cast<double>(feet.y),
                              static_cast<double>(feet.z));
                nav_trace::say(buf);
                std::fflush(stdout);
            }
        }
    }

    const VoxelEngine::mob_loop::Step step =
        VoxelEngine::mob_loop::step(*profile, attributes, state, body.fight);
    const bool was_fleeing = body.fleeing;
    body.fleeing = step.flee;
    if (step.hit && player != nullptr) {
        // The game's own receiving entry (`take_mob_hit`): the health chain, and the shove away
        // from the attacker. Sending only `hurt` gave the player no knockback at all.
        player->mob_hit(step.hit_damage, feet);
        std::printf("[v1] mob: %s hits the player for %.1f, the player has %.1f\n",
                    body.name.c_str(), static_cast<double>(step.hit_damage),
                    static_cast<double>(player->health()));
        std::fflush(stdout);
    }
    // `_give_up`: the policy's own end-of-fight -- target, anger, route, plan and goal
    // all go together. Leaving `route_job` set here would let a stale answer land later
    // and install a route nobody is walking.
    if (step.give_up) {
        body.has_target = false;
        body.anger_ticks = 0;
        abandon_route(body);
        body.has_planned_goal = false;
        body.has_route_goal = false;
        body.plan_role = "";
        body.repath_ticks = 0;
        body.replan_pending = false;
        body.blocked_ticks = 0;
        body.chase_wait_ticks = 0;
        body.chase_search_scale = 1;
    }
    if (body.fight.dead) body.has_target = false;
    // `_give_up`'s patience: plans that keep answering empty get sixty ticks before the fight
    // ends -- the target, the anger and the route all go together. A pressing body and one
    // still in water are walking, not waiting (`goblin_think.cpp`'s chase_wait_ticks_).
    if (body.has_target && body.route_at >= body.route.size() && !step.press && !swim.stroke) {
        if (++body.chase_wait_ticks > kChaseWaitTicks) {
            body.has_target = false;
            body.anger_ticks = 0;
            abandon_route(body);
            body.has_planned_goal = false;
            body.has_route_goal = false;
            body.plan_role = "";
            body.repath_ticks = 0;
            body.replan_pending = false;
            body.blocked_ticks = 0;
            body.chase_search_scale = 1;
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
            if (body.route_job == 0 && VoxelEngine::mob_stroll::due(idle)) {
                const double angle =
                    std::uniform_real_distribution<double>(-3.14159265, 3.14159265)(rng_);
                const VoxelEngine::mob_stroll::Goal goal =
                    VoxelEngine::mob_stroll::pick(feet.x, feet.z, angle, 4.0);
                const farlands::Vec3 stand{static_cast<float>(goal.x), feet.y,
                                           static_cast<float>(goal.z)};
                body.strolling = false;
                body.stroll_reaimed = false;
                // The answer lands the stroll (`route_answered`'s idle branch): the walk,
                // the rest clock and the trace's line all wait for it.
                ask_route(body, map, feet, stand, "idle", kStrollExpansions, kStrollPlanMs, 1);
            }
        }
    }
    if (body.strolling && body.route_at >= body.route.size()) body.strolling = false;

    // The wish its decision asks for: along the route, at the player, away from it, or the idle
    // stroll V1 has always walked. Flat, because the sim owns falling and climbing.
    body.wish = wish;
    body.state = "wandering";
    const float flat = std::hypot(target.x - feet.x, target.z - feet.z);
    // The wet chase (`_update_enemy`'s liquid branch): a target standing in liquid is a cell a
    // route cannot answer -- the goal anchors on dry ground -- so on dry land the route is
    // dropped; in the water itself the swim below walks or swims at it.
    const bool wet_chase = step.chase && (mob_wet || target_wet);
    if (wet_chase && target_wet && !mob_wet) {
        abandon_route(body);
        body.has_planned_goal = false;
    }
    // In reach the route goes (`stop_walking`): the last pace is walked at the player,
    // not along a route that is already there.
    if (step.press) abandon_route(body);
    const bool route_left = body.route_at < body.route.size();
    const bool routed =
        !wet_chase && (step.chase || body.strolling || body.looting) && route_left;
    if (!step.flee && (mob_wet || route_left)) {
        // `_steer`: water swims its route or the shore; dry land walks it -- the hop,
        // the corner press, the climb and the give-ups all live in vk_mob_steer.
        SteerContext ctx;
        ctx.enemy_at = body.has_target ? &target : nullptr;
        ctx.wet_target = target_wet;
        ctx.closing = step.press;
        steer_route(body, map, feet, &ctx);
    } else if (step.flee) {
        flee_wish(body, map, feet, target, flat, mob_wet, was_fleeing);
    } else if ((step.chase || step.press) && flat > 1e-4f) {
        // In reach, or no route to walk: straight at the player.
        body.wish = farlands::Vec3{(target.x - feet.x) / flat, 0.0f,
                                   (target.z - feet.z) / flat};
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
