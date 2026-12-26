// The mobs' frame: see vk_mobs.hpp. `MobSim::drive`, with the crowd's pass after the 20 Hz decisions
// and before the sim, so a parked body skips both the step and the wish loop's queries.

#include "src/client/mobs/vk_mobs.hpp"

#include "src/client/mobs/vk_mob_files.hpp"

#include "core/mob_equipment.hpp"
#include "core/mob_pace.hpp"
#include "core/mob_stroll.hpp"
#include "core/mob_swim.hpp"
#include "engine/collision_resolver.hpp"
#include "engine/sleep_policy.hpp"
#include "engine/tick_bracket.hpp"
#include "src/client/render/vk_items.hpp"
#include "src/client/mobs/vk_nav_trace.hpp"
#include "src/client/player/vk_player.hpp"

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

void MobSim::drive(const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
                 const farlands::Vec3& eye, const farlands::Vec3& wish, double delta,
                 bool world_settled, const std::string& name, PlayerBody* player,
                 ItemDrops& drops) {
    // The world the next draw shades the parts from: `draw_parts` is const and is handed only the
    // overlay, so the frame's own map is kept here, where every body's decision already reads it.
    map_ = &map;
    // The crowd's push list takes the player as one of its bodies (`vk_mobs_crowd.cpp`), and this
    // is the one call a frame that is handed them.
    player_ = player;
    // The route answers, drained once a frame before any body steps (`vk_mob_paths.cpp`).
    poll_routes(map);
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
        auto body = std::make_unique<MobBody>();
        body->uid = static_cast<int32_t>(bodies_.size());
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
        // The model is the draw side's to resolve on the first posed frame.
        body->model_index = MobBody::kModelUnresolved;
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

    for (const std::unique_ptr<MobBody>& body : bodies_) {
        // Parked is the game's "physics off" (`goblin_frame.cpp`): no think, look or tick debt.
        if (body->dead || body->asleep) continue;
        // The decisions this frame is worth: the same 20 Hz clock the bodies move on, counted
        // here so the frame rate cannot change how often a mob thinks or how often it swings.
        body->tick_accum += delta;
        int32_t ticks =
            static_cast<int32_t>(body->tick_accum / VoxelEngine::mob_loop::kTickSeconds);
        body->tick_accum -= static_cast<double>(ticks) * VoxelEngine::mob_loop::kTickSeconds;
        // The sim's own catch-up cap (`accumulate_and_tick`'s max_ticks): never more than
        // four ticks a frame, and a frame still behind starts over rather than paying the
        // whole debt at once. Uncapped, one hitch is a hundred think ticks in a frame.
        if (ticks > 4) {
            ticks = 4;
            body->tick_accum = 0.0;
        }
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

    // The crowd's own pass (`vk_mobs_crowd.cpp`), before the sim loop so a body parked this
    // frame does not move this frame.
    crowd_step(map, eye, delta, drops);

    // The session trace (`nav_trace.cpp`): the player's own step lines and the once-a-second
    // sample, fed from the same frame the crowd just settled. It records only once a body
    // exists, the way the game's recorder installs on the first goblin.
    if (player != nullptr && !player->dead()) {
        const farlands::Vec3 feet = player->position();
        nav_trace::tick(*this, &map, &feet, delta);
    } else {
        nav_trace::tick(*this, &map, nullptr, delta);
    }
    nav_trace::piles(drops, delta);

    // The physics tick's bracket (`engine/tick_bracket.hpp`): the time inside the sim loop, not
    // the number of ticks. One sample a frame, reported every 200 ticks -- ten seconds at 20 Hz.
    static VoxelEngine::tick_bracket::Bracket bracket;
    const auto bracket_start = std::chrono::steady_clock::now();

    VoxelEngine::PlayerInput input;
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        // Parked holds its pose -- the game's `render_frames(false)` once the turn settles.
        if (body->dead || body->asleep) continue;
        // The jump decisions are the steer layer's (`vk_mob_steer.cpp`), made on the body's
        // own 20 Hz tick beside the wish; this frame only spends the one it asked for, the
        // way `jump_` is read once a physics tick in the game.
        if (body->jump_pressed) {
            body->sim.queue_jump();
            ++body->jumps;
            body->jump_pressed = false;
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
        // The attack swing's clock, spent a frame at a time: the pose reads what is left to
        // place itself in the strike (`mob_pose::kAttackSwingSeconds`).
        body->attack_anim_left = std::max(0.0, body->attack_anim_left - delta);
        // The drawn position is the sim's own blend (`MobBody::drawn_position`): the sim keeps the
        // previous and current tick positions and the fraction between them, so the draw does
        // not overwrite a frame's worth of them itself.
        ease_turned(*body, delta);
    }
    // A parked body's turn still settles: the game's `_process` keeps `turn()` running until
    // the yaw is inside kTurnSettled and only then stops the render frames. The ease is the
    // one thing it pays for, and only until it arrives -- `vk_mobs_head.cpp`'s ease_turned.
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        if (body->dead || !body->asleep) continue;
        const bool turned =
            std::fabs(mob_head::shortest_arc(body->facing, body->facing_target)) >=
            mob_head::kTurnSettled;
        const bool head_settled =
            std::fabs(body->head.step_yaw - body->head.limit_yaw) < mob_head::kTurnSettled &&
            std::fabs(body->head.step_pitch - body->head.limit_pitch) <
                mob_head::kTurnSettled &&
            std::fabs(mob_head::shortest_arc(body->head.yaw, body->head.step_yaw)) <
                mob_head::kTurnSettled &&
            std::fabs(body->head.pitch - body->head.step_pitch) < mob_head::kTurnSettled;
        if (turned || !head_settled) ease_turned(*body, delta);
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
                                 [](const std::unique_ptr<MobBody>& body) { return body->dead; }),
                  bodies_.end());
    for (const std::unique_ptr<MobBody>& body : bodies_) {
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

} // namespace detail
} // namespace vk1
