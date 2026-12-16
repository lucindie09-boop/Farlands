// The mobs' frame: see vk_mobs.hpp. This is `Mobs::drive`, moved out of vk_mobs.cpp verbatim
// when the file reached its line cap, with the crowd's pass added at one point in the frame.
//
// The crowd's pass runs after the 20 Hz decisions and before the sim, so a body the sleep policy
// parks this frame does not move this frame; a parked body is skipped by the wish loop too, which
// is what keeps a crowd of thirty from costing thirty bodies' worth of route and jump queries.

#include "tools/vk/vk_mobs.hpp"

#include "tools/vk/vk_mob_files.hpp"

#include "core/mob_equipment.hpp"
#include "core/mob_jump.hpp"
#include "core/mob_pace.hpp"
#include "core/mob_stroll.hpp"
#include "core/mob_swim.hpp"
#include "engine/collision_resolver.hpp"
#include "engine/sleep_policy.hpp"
#include "engine/tick_bracket.hpp"
#include "tools/vk/vk_items.hpp"
#include "tools/vk/vk_nav_trace.hpp"
#include "tools/vk/vk_player.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

namespace vk1 {
namespace detail {

namespace {

// Where a body can stand at (x, z), the same scan vk_mobs.cpp uses for a placed body: down from
// `top` to the first solid cell, then up until the standing box is clear.
bool place_on_ground(const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
                     float x, float z, int32_t top, farlands::Vec3& feet) {
    const int32_t block_x = static_cast<int32_t>(std::floor(x));
    const int32_t block_z = static_cast<int32_t>(std::floor(z));
    for (int32_t y = std::min(top, VoxelEngine::WORLD_HEIGHT_Y - 1); y > 0; --y) {
        if (static_cast<VoxelEngine::BlockID>(map.get_block_world(block_x, y, block_z)) ==
            VoxelEngine::BlockIDs::AIR) {
            continue;
        }
        for (int32_t lift = 1; lift <= 4; ++lift) {
            const farlands::Vec3 candidate{std::floor(x) + 0.5f,
                                           static_cast<float>(y + lift) + 0.02f,
                                           std::floor(z) + 0.5f};
            const farlands::Aabb box(candidate, VoxelEngine::PlayerSim::STANDING_SIZE);
            if (lift == 4 || !resolver.is_aabb_solid(box)) {
                feet = candidate;
                return true;
            }
        }
    }
    return false;
}

} // namespace

void Mobs::drive(const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
                 const farlands::Vec3& eye, const farlands::Vec3& wish, double delta,
                 bool world_settled, const std::string& name, PlayerBody* player,
                 ItemDrops& drops) {
    // The world the next draw shades the parts from: `draw_parts` is const and is handed only the
    // overlay, so the frame's own map is kept here, where every body's decision already reads it.
    map_ = &map;
    // The crowd's push list takes the player as one of its bodies (`vk_mobs_crowd.cpp`), and this
    // is the one call a frame that is handed them.
    player_ = player;
    // Bodies already in the world keep their tick whatever `--mob` asked for: an egg, a
    // `/summon` or the G key puts one down without the option, and a run with nothing to
    // spawn AND nothing to drive is the only early return.
    if (bodies_.empty() && name.empty()) return;
    if (!load()) return;
    if (bodies_.empty()) {
        if (!world_settled) return;
        const VoxelEngine::MobAttributes* attributes =
            VoxelEngine::MobRegistry::get_instance().find(name);
        if (attributes == nullptr) {
            if (!missing_reported_) {
                missing_reported_ = true;
                std::printf("[v1] mob: no entry '%s' in data/mobs.json\n", name.c_str());
                std::fflush(stdout);
            }
            return;
        }
        auto body = std::make_unique<Body>();
        body->name = name;
        body->attributes = attributes;
        // On the ground beside the player, the way the player's own body is placed: the feet go
        // one block above the first solid cell and up until the box is clear.
        if (!place_on_ground(map, resolver, eye.x + 3.5f, eye.z,
                             static_cast<int32_t>(std::floor(eye.y - 1.0f)), body->spawn)) {
            return;
        }
        body->sim.reset(body->spawn);
        // The first sample pair: a body drawn before its first tick stands still at its feet
        // (the sim's own two positions are both the spawn until it ticks).
        body->facing_target = body->facing;
        body->fight.health = attributes->health;
        body->wish = wish;
        body->model_index = model_for(name);
        if (body->model_index < 0) return;
        roll_kit(*body);
        // The mob's own numbers, through the same sim knobs the goblin node sets from the same file.
        body->sim.set_body_height(attributes->height);
        body->sim.set_safe_fall_distance(attributes->safe_fall_distance);
        body->sim.set_fall_damage_multiplier(attributes->fall_damage_multiplier);
        body->sim.set_knockback_resistance(attributes->knockback_resistance);
        const double pace = VoxelEngine::mob_pace::move_speed(attributes->speed, "chasing");
        std::printf("[v1] mob: %s at %.2f,%.2f,%.2f -- height %.2f, speed %.2f (%.2f blocks/s, "
                    "%.2f of the player's walk), health %.1f, damage %.1f\n",
                    name.c_str(), static_cast<double>(body->spawn.x),
                    static_cast<double>(body->spawn.y), static_cast<double>(body->spawn.z),
                    static_cast<double>(attributes->height),
                    static_cast<double>(attributes->speed), pace,
                    VoxelEngine::mob_pace::speed_multiplier(attributes->speed, "chasing"),
                    static_cast<double>(attributes->health),
                    static_cast<double>(attributes->damage));
        std::fflush(stdout);
        bodies_.push_back(std::move(body));
        return;
    }

    for (const std::unique_ptr<Body>& body : bodies_) {
        // The decisions this frame is worth: the same 20 Hz clock the bodies move on, counted
        // here so the frame rate cannot change how often a mob thinks or how often it swings.
        body->tick_accum += delta;
        const int32_t ticks =
            static_cast<int32_t>(body->tick_accum / VoxelEngine::mob_loop::kTickSeconds);
        body->tick_accum -= static_cast<double>(ticks) * VoxelEngine::mob_loop::kTickSeconds;
        for (int32_t i = 0; i < ticks; ++i) {
            step_body(*body, map, eye, wish, player, drops);
            update_look(*body, eye, player != nullptr && !player->dead());
        }
    }

    // D3: the timed spawn is V1's own rule, not the game's, so it runs only when a run asks.
    if (!timed_spawn_reported_) {
        timed_spawn_reported_ = true;
        std::printf("[v1] mob: timed spawn %s -- %s\n", timed_spawn_ ? "on" : "off",
                    timed_spawn_ ? "one every 200 ticks, 4 at most"
                                : "one body from --mob, none arrives by itself");
        std::fflush(stdout);
    }
    if (timed_spawn_) {
        spawn_if_due(map, eye, delta, world_settled, player);
    }

    // The crowd's own pass: every body's distance to the player in one walk, the sleep policy
    // over the whole crowd, the push apart, the torches it carries and the route budget the
    // bodies draw from (`vk_mobs_crowd.cpp`). Before the sim loop, so a body parked this
    // frame does not move this frame.
    crowd_step(map, eye, delta);

    // The session trace (`nav_trace.cpp`): the player's own step lines and the once-a-second
    // sample, fed from the same frame the crowd just settled. It records only once a body
    // exists, the way the game's recorder installs on the first goblin.
    if (player != nullptr && !player->dead()) {
        const farlands::Vec3 feet = player->position();
        nav_trace::tick(*this, &map, &feet, delta);
    } else {
        nav_trace::tick(*this, &map, nullptr, delta);
    }

    // The physics tick's bracket (`engine/tick_bracket.hpp`): the time inside the sim loop, not
    // the number of ticks. One sample a frame, reported every 200 ticks -- ten seconds at 20 Hz.
    static VoxelEngine::tick_bracket::Bracket bracket;
    const auto bracket_start = std::chrono::steady_clock::now();

    VoxelEngine::PlayerInput input;
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (body->dead) continue;
        // The route's next cell, as the body stands now: what it is walking at, and what it would
        // have to climb to get there. `step_body` (vk_mob_fight.cpp) builds the wish; this adjusts
        // it for a way that goes up, because a wish along the ground plane cannot climb.
        const farlands::Vec3 feet = body->sim.get_position();
        if (body->route_at < body->route.size()) {
            const farlands::Vec3& next = body->route[body->route_at];
            const double rise = static_cast<double>(next.y) - static_cast<double>(feet.y);
            const double flat =
                std::hypot(static_cast<double>(next.x - feet.x),
                           static_cast<double>(next.z - feet.z));
            if (rise > 0.05 && flat > 0.05) {
                // At the cell itself: the body walks into the step, which is where a jump has a
                // wall to leave from, instead of strolling past under it.
                body->wish = farlands::Vec3{static_cast<float>((next.x - feet.x) / flat), 0.0f,
                                            static_cast<float>((next.z - feet.z) / flat)};
            }
            VoxelEngine::mob_jump::Query query;
            query.speed = body->speed;
            query.next_rise = rise;
            query.distance = flat;
            query.route_rises =
                body->route_at + 1 < body->route.size() &&
                static_cast<double>(body->route[body->route_at + 1].y) >
                    static_cast<double>(next.y) + 0.05;
            query.on_ground = body->sim.is_on_floor();
            // Pressed: the body wants to walk but is barely moving, which is what a wall under a
            // step looks like from here. The sim keeps no such flag of its own.
            query.pressed = rise > 0.05 && body->speed < VoxelEngine::mob_jump::kHopMinSpeed;
            query.runup_ticks = body->runup_ticks;
            if (VoxelEngine::mob_jump::wants_jump(query)) {
                body->sim.queue_jump();
                ++body->jumps;
                body->runup_ticks = 0;
                std::printf("[v1] mob: %s jumps at %.2f blocks up (jump %d)\n",
                            body->name.c_str(), rise, body->jumps);
                std::fflush(stdout);
            } else if (rise > 0.05) {
                ++body->runup_ticks;
            } else {
                body->runup_ticks = 0;
            }
        } else {
            body->runup_ticks = 0;
        }
        input.wish_direction = body->wish;
        input.yaw = std::atan2(body->wish.x, -body->wish.z);
        // The pace the sim asks for, from the body's own state word the way the game's
        // `speed_state_` does (`goblin_think.cpp`): chasing and its routed form run the
        // chase pace, the loot errand its own, a flee its own, and everything else --
        // wandering, strolling, swimming, pressing -- the idle stroll. A state name the
        // pace table does not know is the game's own default anyway, so "idle" is exact.
        const char* pace = "idle";
        if (body->looting || body->loot_target_id > 0 || body->inspect_ticks > 0) {
            pace = "loot";
        } else if (std::strcmp(body->state, "fleeing") == 0) {
            pace = "fleeing";
        } else if (std::strcmp(body->state, "chasing") == 0 ||
                   std::strcmp(body->state, "routed") == 0) {
            pace = "chasing";
        }
        // The ticks this frame is worth: the sim's own 20 Hz clock, as the player's body uses.
        body->sim.accumulate_and_tick(
            delta, input, resolver, body->attributes->step_height,
            static_cast<float>(
                VoxelEngine::mob_pace::speed_multiplier(body->attributes->speed, pace)));
        const farlands::Vec3 at = body->sim.get_position();
        body->walked = static_cast<double>(std::hypot(at.x - body->spawn.x, at.z - body->spawn.z));
        // The sim's velocity is blocks a tick; the walk amount wants blocks a second.
        const farlands::Vec3 velocity = body->sim.get_velocity();
        body->speed = std::hypot(static_cast<double>(velocity.x), static_cast<double>(velocity.z)) *
                      VoxelEngine::mob_rig::kTickRate;
        VoxelEngine::mob_rig::advance(body->swing,
                                      VoxelEngine::mob_rig::amount_for_speed(body->speed), delta);
        // The idle clip's clock, the frame pass's own `_idle_time += delta`: it runs whether
        // the body walks or stands, and the draw reads its phase against the clip's length.
        body->idle_time += delta;
        // The inspection pose's own share, the frame pass's `_inspect_share`: 0.2 s up while
        // the item is being looked at, 0.28 s down afterwards (`hold_inspect_pose`).
        {
            const double target = body->inspect_ticks > 0 && body->main_hand > 0 ? 1.0 : 0.0;
            const double seconds = target > 0.5 ? 0.2 : 0.28;
            const double step = delta / seconds;
            body->inspect_share = target > body->inspect_share
                                      ? std::min(target, body->inspect_share + step)
                                      : std::max(target, body->inspect_share - step);
        }
        // The drawn position is the sim's own blend (`Body::drawn_position`): the sim keeps the
        // previous and current tick positions and the fraction between them, so the draw does
        // not overwrite a frame's worth of them itself.
        // The body's turn eases on the drawn frame, not once per tick: `goblin_frame.cpp`'s
        // `turn`, 0.3 of the rest per tick blended by this frame's share of one.
        const double blend = std::clamp(
            1.0 - std::pow(1.0 - mob_head::kTurnEase, delta * VoxelEngine::mob_rig::kTickRate),
            0.0, 1.0);
        body->facing = std::remainder(
            body->facing + mob_head::shortest_arc(body->facing, body->facing_target) * blend,
            6.283185307179586);
        // The head's own frame ease, the game's `turn_head` / `crowd_frame` neck: the step clock
        // turns `step_yaw`/`step_pitch` at most `kHeadTurnPerTick` every 0.05 s toward the tick's
        // clamped target, then the drawn turn eases onto that step at `1 - exp(-delta / ease)` --
        // quick while a look is held and gentle on the way back to rest.
        body->head.accum += delta;
        int32_t steps = 0;
        while (body->head.accum >= mob_head::kHeadStepSeconds) {
            body->head.accum -= mob_head::kHeadStepSeconds;
            ++steps;
        }
        if (steps > 0) {
            const double turn = mob_head::kTurnPerTick * static_cast<double>(steps);
            body->head.step_yaw =
                mob_head::step_toward(body->head.step_yaw, body->head.limit_yaw, turn);
            body->head.step_pitch =
                mob_head::step_toward(body->head.step_pitch, body->head.limit_pitch, turn);
        }
        const double head_ease =
            1.0 - std::exp(-delta / (body->looking ? mob_head::kHeadDrawEase
                                                   : mob_head::kHeadRestEase));
        body->head.yaw += mob_head::shortest_arc(body->head.yaw, body->head.step_yaw) * head_ease;
        body->head.pitch += (body->head.step_pitch - body->head.pitch) * head_ease;
    }
    // The bracket's other end: the sim loop above, and nothing else.
    bracket.add(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                          bracket_start)
                    .count());
    if (bracket.due()) {
        std::printf("[v1] tick: %d ticks, %.3f ms avg, %.3f ms worst\n", bracket.ticks,
                    bracket.average_ms(), bracket.worst_ms);
        std::fflush(stdout);
        bracket.reset();
    }

    bodies_.erase(std::remove_if(bodies_.begin(), bodies_.end(),
                                 [](const std::unique_ptr<Body>& body) { return body->dead; }),
                  bodies_.end());
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (!body->reported && body->sim.is_on_floor()) {
            body->reported = true;
            const farlands::Vec3 at = body->sim.get_position();
            std::printf("[v1] mob: %s landed on the ground at %.2f,%.2f,%.2f\n", body->name.c_str(),
                        static_cast<double>(at.x), static_cast<double>(at.y),
                        static_cast<double>(at.z));
            std::fflush(stdout);
        }
    }
}

void Mobs::update_look(Body& body, const farlands::Vec3& eye, bool look_at_player) {
    // The idle look's own clocks, in `_advance_ticks`' order: the glance's hold counts down a
    // tick at a time and the sway completes a turn every kWalkSwayTicks.
    constexpr double kTau = 6.283185307179586;
    if (body.look_ticks > 0) --body.look_ticks;
    body.sway = std::fmod(body.sway + kTau / mob_head::kWalkSwayTicks, kTau);

    const farlands::Vec3 feet = body.sim.get_position();
    const double height =
        body.attributes != nullptr ? static_cast<double>(body.attributes->height) : 1.8;
    // The walk direction and whether a route is being walked: the walk look is the route
    // step's own (`_pick_walk_look`), so a body steering straight has none.
    const double wish_flat =
        std::hypot(static_cast<double>(body.wish.x), static_cast<double>(body.wish.z));
    const bool walking = body.route_at < body.route.size() && wish_flat > 1.0e-3;
    const double eye_gap = std::sqrt(
        static_cast<double>((eye.x - feet.x) * (eye.x - feet.x) +
                            (eye.y - feet.y) * (eye.y - feet.y) +
                            (eye.z - feet.z) * (eye.z - feet.z)));

    // The look target, in the game's own priority (`goblin_think.cpp`): the fight owns the
    // head, an inspection or a loot errand keeps it, the watch on the player runs whether the
    // body walks or stands, and a walking body looks where it goes while a standing one rolls
    // for a glance.
    farlands::Vec3 point = eye;
    bool have = false;
    if (body.has_target) {
        have = true;
    } else if (body.inspect_ticks > 0) {
        // The keep/throw look: the item in its hands, half a block ahead at chest height --
        // the game's `main_hand_point`, which sits where the held piece is drawn.
        const double c = std::cos(body.facing);
        const double s = std::sin(body.facing);
        point = farlands::Vec3{feet.x + static_cast<float>(0.5 * s),
                               feet.y + static_cast<float>(height * 0.8),
                               feet.z + static_cast<float>(-0.5 * c)};
        have = true;
    } else if (body.looting || body.loot_target_id > 0) {
        point = body.loot_target;
        have = true;
    } else {
        // `_update_gaze`: the watch on the player, inside kLookAtRange of the feet. A held
        // glance is the other goal winning the head, so it cannot start until the hold is out.
        bool gaze_now = false;
        if (body.gazing) {
            if (!look_at_player) {
                body.gazing = false;
            } else {
                --body.gaze_ticks;
                if (body.gaze_ticks > 0 && eye_gap <= mob_head::kLookAtRange) {
                    gaze_now = true;
                } else {
                    body.gazing = false;
                }
            }
        }
        if (!body.gazing && look_at_player && body.look_ticks <= 0 &&
            eye_gap <= mob_head::kLookAtRange &&
            std::uniform_real_distribution<double>(0.0, 1.0)(rng_) < mob_head::kLookAtChance) {
            body.gazing = true;
            std::uniform_int_distribution<int32_t> hold(mob_head::kLookAtMinTicks,
                                                      mob_head::kLookAtMaxTicks);
            body.gaze_ticks = hold(rng_);
            gaze_now = true;
        }
        if (gaze_now) {
            point = eye;
            have = true;
        } else if (walking) {
            // `_pick_walk_look`: a couple of blocks along the walk, drooped by kWalkLookPitch,
            // the sway swinging the direction it measures.
            double dx = static_cast<double>(body.wish.x);
            double dz = static_cast<double>(body.wish.z);
            const double length = std::hypot(dx, dz);
            if (length > 1.0e-6) {
                dx /= length;
                dz /= length;
            }
            const double sway_turn = std::sin(body.sway) * mob_head::kWalkSwayYaw;
            const double c = std::cos(sway_turn);
            const double s = std::sin(sway_turn);
            const double fx = (dx * c + dz * s) * mob_head::kWalkLookDistance;
            const double fz = (-dx * s + dz * c) * mob_head::kWalkLookDistance;
            const double drop = std::hypot(fx, fz) * std::tan(mob_head::kWalkLookPitch);
            point = farlands::Vec3{
                feet.x + static_cast<float>(fx),
                feet.y + static_cast<float>(mob_head::kWalkLookHeight - drop),
                feet.z + static_cast<float>(fz)};
            have = true;
        } else if (body.route_at >= body.route.size()) {
            // The glance (`pick_look`): a held look runs out to the rest pose first, and only
            // then does the 1-in-120 roll get another chance at one.
            if (body.look_ticks <= 0) {
                body.looking = false;
                if (std::uniform_real_distribution<double>(0.0, 1.0)(rng_) <
                    mob_head::kLookChance) {
                    std::uniform_real_distribution<double> angle(0.0, kTau);
                    std::uniform_real_distribution<double> distance(1.5, mob_head::kLookRange);
                    std::uniform_real_distribution<double> lift(mob_head::kLookDownLo,
                                                                 mob_head::kLookUpHi);
                    std::uniform_int_distribution<int32_t> hold(mob_head::kLookHoldMin,
                                                                mob_head::kLookHoldMax);
                    const double a = angle(rng_);
                    const double d = distance(rng_);
                    point = farlands::Vec3{feet.x + static_cast<float>(std::cos(a) * d),
                                           feet.y + static_cast<float>(lift(rng_)),
                                           feet.z + static_cast<float>(std::sin(a) * d)};
                    body.look_ticks = hold(rng_);
                    body.looking = true;
                    have = true;
                }
            } else {
                // The hold still has ticks: the head stays on the point it had.
                point = body.look_point;
                have = body.looking;
            }
        } else {
            // A route being walked has the walk look; one that is not (a body stalled mid-route)
            // keeps the point it had, as the game's `has_look_` does.
            point = body.look_point;
            have = body.looking;
        }
    }
    body.look_point = point;
    body.looking = have;

    // The body's turn: toward what it is walking at, this sets the TARGET; `drive` eases the
    // drawn yaw toward it every frame (`goblin_frame.cpp`'s `turn`), because the game's yaw is
    // not stepped once per tick. The target is the SIM's own yaw (`input.yaw` below), from the
    // same wish, so the parts and the movement agree about which way the body faces. A body
    // with nowhere to walk keeps the facing it had -- unless its head is on something, in
    // which case the body is dragged round after it, but never more than kBodyMaxYaw off
    // (`_advance_ticks`' own clamp).
    if (wish_flat > 1.0e-3) {
        body.facing_target =
            std::atan2(static_cast<double>(body.wish.x), -static_cast<double>(body.wish.z));
    }
    if (body.looking && body.route_at >= body.route.size()) {
        const double dx = static_cast<double>(body.look_point.x) - feet.x;
        const double dz = static_cast<double>(body.look_point.z) - feet.z;
        if (dx * dx + dz * dz >= 0.01) {
            const double look_yaw = std::atan2(dx, -dz);
            const double diff = mob_head::shortest_arc(body.facing, look_yaw);
            if (std::fabs(diff) > mob_head::kBodyMaxYaw) {
                body.facing_target = std::remainder(
                    look_yaw - (diff > 0.0 ? mob_head::kBodyMaxYaw : -mob_head::kBodyMaxYaw),
                    kTau);
            }
        }
    }

    // The head's turn: the rest of the way to the point it is looking at, measured from the
    // body's own facing. The neck is taken at 0.8 of the body's height -- where the model's
    // head part sits -- which is all a pitch needs. A body looking at nothing faces where it
    // walks, head level.
    const farlands::Vec3 neck{feet.x,
                              static_cast<float>(static_cast<double>(feet.y) + height * 0.8),
                              feet.z};
    const double want_yaw = body.looking ? mob_head::yaw_to(neck, body.look_point)
                                       : body.facing;
    const double want_pitch =
        body.looking ? mob_head::pitch_to(neck, body.look_point) : 0.0;
    // Relative to the body, clamped to the neck's game limits (1.309 rad of yaw, 75 degrees; 0.698
    // of pitch, 40): the tick target the step clock turns toward (`GoblinModel::turn_head`).
    const double relative = mob_head::shortest_arc(body.facing, want_yaw);
    body.head.limit_yaw = std::clamp(relative, -mob_head::kYawLimit, mob_head::kYawLimit);
    body.head.limit_pitch =
        std::clamp(want_pitch, -mob_head::kPitchLimit, mob_head::kPitchLimit);

    // One line a run, about the rule rather than about one body.
    if (!head_reported_ && (body.head.yaw != 0.0 || body.head.pitch != 0.0)) {
        head_reported_ = true;
        std::printf("[v1] mobs: head look on body 0 -- %.1f degrees of yaw, %.1f of pitch, "
                    "turning %.1f a tick\n",
                    body.head.yaw * 57.29577951308232, body.head.pitch * 57.29577951308232,
                    mob_head::kTurnPerTick * 57.29577951308232);
        std::fflush(stdout);
    }
}

} // namespace detail
} // namespace vk1
