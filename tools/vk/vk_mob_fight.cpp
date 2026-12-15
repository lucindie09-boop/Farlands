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
#include "tools/vk/vk_items.hpp"
#include "tools/vk/vk_player.hpp"
#include "tools/vk/vk_scene.hpp"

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

// Where along `direction` a body's box starts, or -1 when the ray misses it. The slab test is
// the one the player's own aim uses, on a box the body's height and one block wide.
float ray_body(const farlands::Vec3& origin, const farlands::Vec3& direction,
               const farlands::Vec3& feet, float height) {
    const float lo[3] = {feet.x - 0.3f, feet.y, feet.z - 0.3f};
    const float hi[3] = {feet.x + 0.3f, feet.y + height, feet.z + 0.3f};
    const float o[3] = {origin.x, origin.y, origin.z};
    const float d[3] = {direction.x, direction.y, direction.z};
    float near = 0.0f;
    float far = 1e9f;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::fabs(d[axis]) < 1e-6f) {
            if (o[axis] < lo[axis] || o[axis] > hi[axis]) return -1.0f;
            continue;
        }
        const float t1 = (lo[axis] - o[axis]) / d[axis];
        const float t2 = (hi[axis] - o[axis]) / d[axis];
        near = std::max(near, std::min(t1, t2));
        far = std::min(far, std::max(t1, t2));
    }
    return far >= near ? near : -1.0f;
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
    const bool sees = clear_line(map, head, eye);
    const farlands::Vec3 span = sub(eye, head);
    const float gap = std::sqrt(span.x * span.x + span.y * span.y + span.z * span.z);

    // The route, when the fight is not already in reach: the game's own field, replanned once a
    // second (a target that walks behind a hill is why a chase is replanned at all). A failed
    // field leaves no route and the body presses straight at the player, as V1 always did.
    ++body.fight_tick;
    constexpr int32_t kReplanTicks = 20;
    constexpr float kWaypointReach = 0.55f;
    // The give-up clock, before the re-plan: three seconds at the same gap drops the route, and
    // the refusal the drop leaves behind keeps the next attempt off that same head for two seconds
    // (the game's `_give_up`, `goblin_move.cpp`: the route goes, because asking again from the same
    // cell comes back with the same wall).
    const bool chasing_now = body.has_target && gap > profile->reach;
    const char* giveup_reason = nullptr;
    float gained = 0.0f;
    if (tick_giveup(body.giveup, gap, chasing_now, &giveup_reason, gained)) {
        body.route.clear();
        body.route_at = 0;
        // The trace's tally: a dropped route, by the game's own word for a stall.
        body.giveup.replans += 1;
        body.giveup.last_reason = "not getting closer (stuck)";
        std::printf("[v1] route: %s gave up after %.1f s, %.1f blocks gained, reason '%s' "
                    "(%d this run)\n",
                    body.name.c_str(),
                    static_cast<double>(kGiveUpTicks) * VoxelEngine::mob_loop::kTickSeconds,
                    static_cast<double>(gained), giveup_reason,
                    static_cast<int>(body.giveup.gave_up));
        std::fflush(stdout);
    }
    if (chasing_now && body.giveup.refuse_ticks == 0 &&
        body.fight_tick - body.route_tick >= kReplanTicks) {
        // One drain for the whole crowd (`vk_mobs_crowd.cpp`): a plan is a bounded Dijkstra, and
        // a body that cannot get one this frame keeps the route it has and asks again next frame.
        if (route_budget_left()) {
            body.route_tick = body.fight_tick;
            body.route.clear();
            body.route_at = 0;
            plan_route(sampler_for(map), feet, eye, attributes.height, body.route);
            body.giveup.replans += 1;
            body.giveup.last_reason = "target moved";
        }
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
    if (!body.has_target && profile->hunts && sees && gap <= profile->aggro_range) {
        body.has_target = true;
        state.has_target = true;
        // A stroll or a loot errand is not a fight: the route it planned is dropped for the chase.
        body.strolling = false;
        body.looting = false;
        std::uniform_int_distribution<int32_t> anger(attributes.anger_min_ticks,
                                                     attributes.anger_max_ticks);
        body.anger_ticks = anger(rng_);
        std::printf("[v1] mob: %s noticed the player at %.2f blocks, anger %d ticks\n",
                    body.name.c_str(), static_cast<double>(gap), body.anger_ticks);
        std::fflush(stdout);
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
    if (body.anger_ticks > 0) --body.anger_ticks;
    // The receiver's own clock, one tick at a time: the hurt window a punch opens and the armour's
    // arithmetic both live in `core/mob_hurt.hpp`.
    VoxelEngine::mob_hurt::tick(body.hurt_window);

    // The idle stroll (`goblin_think.cpp:101-107`): a grounded body with no target, no route and
    // nothing to loot rolls 1 in 120 a tick for a walk 4 blocks off, and plans it with the same
    // field the chase uses. Off the fight only; the game's own policy says which bodies wander.
    if (!step.chase && !step.flee && !step.press && !swim.stroke) {
        if (body.idle_ticks > 0) --body.idle_ticks;
        farlands::Vec3 loot{};
        if (!loot_wish(body, drops, loot)) {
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
                if (plan_route(sampler_for(map), feet, stand, attributes.height, body.route)) {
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
    const bool routed =
        (step.chase || body.strolling || body.looting) && body.route_at < body.route.size();
    if (routed) {
        // The planner's own waypoint, which is the one cell it says leads to the player.
        const farlands::Vec3& next = body.route[body.route_at];
        const float dx = next.x - feet.x;
        const float dz = next.z - feet.z;
        const float length = std::hypot(dx, dz);
        if (length > 1e-4f) body.wish = farlands::Vec3{dx / length, 0.0f, dz / length};
    } else if ((step.flee || step.chase) && flat > 1e-4f) {
        // In reach, or no route to walk: straight at the player, or straight away.
        const float sign = step.flee ? -1.0f : 1.0f;
        body.wish = farlands::Vec3{(eye.x - feet.x) / flat * sign, 0.0f,
                                   (eye.z - feet.z) / flat * sign};
    }
    if (step.flee) body.state = "fleeing";
    if (step.chase) body.state = routed ? "routed" : "chasing";
    if (body.strolling && !step.chase) body.state = "strolling";
    if (swim.stroke) body.state = "swimming";
    if (step.press) body.state = "pressing";

    // Something on the ground near an idle body: it walks to the pile, takes one, looks at it and
    // keeps a tool or throws it back (`goblin_loot.cpp`, `core/mob_loot`). A body already holding a
    // kept item does not go again -- the game's own stop, because a goblin's main hand holds one.
    if (!step.chase && !step.flee && !step.press) take_loot(body, drops);
    if (!step.chase && !step.flee && !step.press) {
        farlands::Vec3 pile{};
        if (loot_wish(body, drops, pile)) {
            // A pile it is not standing in is a route, not a wish: the field plans the short way
            // (a body behind the corner of a fence walks round it), and the take still gates on
            // the game's own reach (`core/mob_loot::in_reach`). A new pile, or one that moved,
            // is a new plan; the pile it is already walking to keeps the route it has.
            const float moved = std::hypot(pile.x - body.loot_target.x, pile.z - body.loot_target.z);
            if (!body.looting || moved > 0.75f) {
                if (!body.looting) body.loot_start = feet;
                body.looting = true;
                body.loot_target = pile;
                body.route.clear();
                body.route_at = 0;
                float length = std::hypot(pile.x - feet.x, pile.z - feet.z);
                const char* how = "straight";
                if (route_budget_left() &&
                    plan_route(sampler_for(map), feet, pile, attributes.height, body.route)) {
                    length = 0.0f;
                    farlands::Vec3 from = feet;
                    for (const farlands::Vec3& way : body.route) {
                        length += std::hypot(way.x - from.x, way.z - from.z);
                        from = way;
                    }
                    how = "by its route";
                    body.giveup.replans += 1;
                    body.giveup.last_reason = "pile moved";
                }
                body.loot_route_length = length;
                std::printf("[v1] loot: %s walks %.2f blocks %s to the pile at %.2f,%.2f,%.2f\n",
                            body.name.c_str(), static_cast<double>(length), how,
                            static_cast<double>(pile.x), static_cast<double>(pile.y),
                            static_cast<double>(pile.z));
                std::fflush(stdout);
            }
            const farlands::Vec3& step_to =
                body.route_at < body.route.size() ? body.route[body.route_at] : pile;
            const float dx = step_to.x - feet.x;
            const float dz = step_to.z - feet.z;
            const float length = std::hypot(dx, dz);
            if (length > 1e-4f) {
                body.wish = farlands::Vec3{dx / length, 0.0f, dz / length};
            }
            body.state = "looting";
        } else {
            // Nothing to fetch: the errand is over, and the route it planned goes with it.
            if (body.looting) {
                body.looting = false;
                body.route.clear();
                body.route_at = 0;
                body.loot_route_length = 0.0f;
            }
        }
    }

    if (!body.fight.dead) return;
    finish_death(body, drops);
}

bool Mobs::aimed(const Camera& camera, double reach) const {
    return aimed_at(camera, reach) >= 0.0f;
}

float Mobs::aimed_at(const Camera& camera, double reach) const {
    float forward[3] = {0.0f, 0.0f, -1.0f};
    camera_forward(camera, forward);
    const farlands::Vec3 origin{camera.x, camera.y, camera.z};
    const farlands::Vec3 direction{forward[0], forward[1], forward[2]};
    float nearest = -1.0f;
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (body->dead) continue;
        const float at = ray_body(origin, direction, body->drawn_position(),
                                  body->attributes->height);
        if (at < 0.0f || at > static_cast<float>(reach)) continue;
        if (nearest < 0.0f || at < nearest) nearest = at;
    }
    return nearest;
}

float Mobs::player_swing(const Camera& camera, double reach, float half_hearts,
                         const farlands::Vec3& extra) {
    float forward[3] = {0.0f, 0.0f, -1.0f};
    camera_forward(camera, forward);
    const farlands::Vec3 origin{camera.x, camera.y, camera.z};
    const farlands::Vec3 direction{forward[0], forward[1], forward[2]};
    Body* nearest = nullptr;
    float nearest_at = 0.0f;
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (body->dead) continue;
        const float at = ray_body(origin, direction, body->drawn_position(),
                                  body->attributes->height);
        if (at >= 0.0f && at <= static_cast<float>(reach) &&
            (nearest == nullptr || at < nearest_at)) {
            nearest = body.get();
            nearest_at = at;
        }
    }
    if (nearest == nullptr) return 0.0f;
    const farlands::Vec3 at{camera.x, camera.y, camera.z};
    // The game's landing, `Goblin::apply_knockback`: the body is shoved first, and the shove is the
    // hurt window's gate -- a hit inside the first half of the window that is not bigger moves the
    // body nowhere and costs it nothing.
    if (!nearest->sim.shove(at, extra)) {
        std::printf("[v1] mob: swing at %s resisted, still in its hurt window\n",
                    nearest->name.c_str());
        std::fflush(stdout);
        return 0.0f;
    }
    // Then the window and the armour (`_take_hurt` through `mob_hurt`), then health.
    VoxelEngine::DamageSource source;
    source.amount = half_hearts;
    source.by_attacker = true;
    source.attacker_position = at;
    const float cost = VoxelEngine::mob_hurt::hurt_body(nearest->hurt_window, source,
                                                        nearest->attributes->armor);
    const VoxelEngine::mob_loop::HitResult hit =
        VoxelEngine::mob_loop::take_player_hit(nearest->fight, cost);
    std::printf("[v1] mob: swing at %s from %.2f blocks for %.1f (%.1f through armor %0.1f): "
                "%.1f -> %.1f%s\n",
                nearest->name.c_str(), static_cast<double>(nearest_at),
                static_cast<double>(half_hearts), static_cast<double>(cost),
                static_cast<double>(nearest->attributes->armor), static_cast<double>(hit.before),
                static_cast<double>(hit.after), hit.died ? ", it dies" : "");
    std::fflush(stdout);
    // Being hit is taken personally (`apply_knockback`'s own tail): the anger window rolls, the
    // puncher becomes the body to walk at, and a pack's body shouts at the rest of its pack.
    provoke(*nearest, at, hit.died);
    return hit.before - hit.after;
}

void Mobs::provoke(Body& struck, const farlands::Vec3& attacker, bool died) {
    if (died) return;
    const VoxelEngine::BehaviorProfile* own =
        VoxelEngine::BehaviorRegistry::get_instance().for_mob(struck.name);
    if (own == nullptr) return;
    const farlands::Vec3 here = struck.sim.get_position();
    const float shout = own->shout_radius(struck.attributes->alert_box);
    const bool shouts = VoxelEngine::BehaviorPolicy::idle(*own).shout;
    for (const std::unique_ptr<Body>& other : bodies_) {
        if (other->dead) continue;
        Body& body = *other;
        if (&body != &struck) {
            // Another body hears the shout only inside it, on all three axes, as the game does.
            if (!shouts) continue;
            const farlands::Vec3 there = body.sim.get_position();
            if (std::fabs(there.x - here.x) > shout || std::fabs(there.y - here.y) > shout ||
                std::fabs(there.z - here.z) > shout) {
                continue;
            }
        }
        // Whether it takes the anger at all is its OWN profile's answer, not the striker's.
        const VoxelEngine::BehaviorProfile* profile =
            VoxelEngine::BehaviorRegistry::get_instance().for_mob(body.name);
        if (profile == nullptr) continue;
        VoxelEngine::BehaviorState state;
        state.provoked = true;
        if (!VoxelEngine::BehaviorPolicy::decide(*profile, state).may_target) continue;
        body.has_target = true;
        body.strolling = false;
        body.looting = false;
        std::uniform_int_distribution<int32_t> anger(body.attributes->anger_min_ticks,
                                                     body.attributes->anger_max_ticks);
        body.anger_ticks = anger(rng_);
        std::printf("[v1] mob: %s takes the anger, %d ticks%s\n", body.name.c_str(),
                    body.anger_ticks, &body == &struck ? " (the one struck)" : " (shouted at)");
        std::fflush(stdout);
    }
    (void)attacker;
}

} // namespace detail
} // namespace vk1
