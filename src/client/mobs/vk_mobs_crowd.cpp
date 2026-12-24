// The crowd's pass: one walk over every body, the sleep policy, the push solve and the
// torches. See `src/engine/sleep_policy.hpp`, `src/engine/entity_push.hpp` and
// `src/render/entity_lights.hpp` for the rules; this file is the adapter that feeds them.
//
// Before this pass V1 had no crowd: every body ran its own distance test, its own route and its
// own physics, and two bodies in one place were two silhouettes. The rules already existed in
// `src/engine` with their own tests; what was missing was a caller. This is that caller, and the
// one line it prints says what the crowd cost and what it parked.

#include "src/client/mobs/vk_mobs.hpp"

#include "core/block_types.hpp"
#include "core/mob_rig.hpp"
#include "engine/player_damage.hpp"
// The player is a body in the push solve, so this file needs its whole type and not the
// forward declaration `vk_mobs.hpp` carries.
#include "src/client/player/vk_player.hpp"
#include "engine/entity_push.hpp"
#include "engine/sleep_policy.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// The cutoff budget the LIVE path uses. `goblin.cpp` configures the crowd's `MobSleep` with
// `sleep_knobs()`, whose `cutoff_budget` is 0 -- so `sleep_cutoff` answers INF on every run and
// `run_sleep`'s line is the radius alone: nothing inside SLEEP_RADIUS + hysteresis can park,
// whatever the crowd's size. The twenty-four-body ranking (`MobCrowd::kSleepBudget`,
// `refresh_cutoff`, `sleep_cutoff`) feeds the SCRIPT path's `sleep_awake_distance`, and
// `native_sleep` is on, so it never runs. Reading the script number here parked a whole crowd
// at point blank; the budget that binds in the game is this one.
constexpr int32_t kCutoffBudget = 0;
// The game's physics frame: `MobSleep::run` is a `_physics_process` call and Godot's default
// tick is 60 Hz, so the wake budget of eight is per 1/60 s, not per rendered frame.
constexpr double kSleepStep = 1.0 / 60.0;

// The one world question the sleep policy asks, with the bodies' feet handed in beside the map:
// the policy knows a slot, not a position.
struct GroundContext {
    const VoxelEngine::ChunkMap* map = nullptr;
    const std::vector<farlands::Vec3>* feet = nullptr;
};

bool ground_solid(void* ctx, int slot) {
    const GroundContext* context = static_cast<const GroundContext*>(ctx);
    if (context == nullptr || context->map == nullptr || context->feet == nullptr) return true;
    if (slot < 0 || slot >= static_cast<int>(context->feet->size())) return true;
    const farlands::Vec3& at = (*context->feet)[static_cast<size_t>(slot)];
    const int32_t x = static_cast<int32_t>(std::floor(at.x));
    const int32_t y = static_cast<int32_t>(std::floor(at.y)) - 1;
    const int32_t z = static_cast<int32_t>(std::floor(at.z));
    if (y < 0 || y >= VoxelEngine::WORLD_HEIGHT_Y) return false;
    const VoxelEngine::BlockID id =
        static_cast<VoxelEngine::BlockID>(context->map->get_block_world(x, y, z));
    // `CollisionResolver::is_solid_at`'s own test -- "solid" is what stops a body, so a liquid
    // or any non-solid block under the feet is NOT support and the probe wakes the body.
    return id != VoxelEngine::BlockIDs::AIR &&
           VoxelEngine::BlockRegistry::get_instance().get_block(id).stops_bodies();
}

} // namespace

float MobSim::nearest_distance(const farlands::Vec3& eye) const {
    float nearest = 0.0f;
    bool any = false;
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        if (body->dead) continue;
        const farlands::Vec3 at = body->sim.get_position();
        const float distance = static_cast<float>(
            std::hypot(static_cast<double>(at.x - eye.x), static_cast<double>(at.z - eye.z)));
        if (!any || distance < nearest) nearest = distance;
        any = true;
    }
    return any ? nearest : 0.0f;
}

int32_t MobSim::asleep_count() const {
    int32_t asleep = 0;
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        if (!body->dead && body->asleep) ++asleep;
    }
    return asleep;
}

void MobSim::crowd_step(const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye, double delta,
                        ItemDrops& drops) {
    // The map the draw shades from, kept for the same reason `drive` keeps it: the crowd is the
    // last thing to see this frame's world before the frame is recorded.
    map_ = &map;

    // The game's damage drain (`MobSleep::run`'s per-body `consume_damage`, run for EVERY
    // registered body, parked ones included): a parked body is not stepped, so the queue is the
    // only place a hit the sim took -- a fall, a drown, a touch -- can ever land. V1's player
    // swings bypass the queue (`player_swing` applies the hurt itself), so what arrives here is
    // the environment's own. `_take_hurt`'s arithmetic: armor-mitigated through the same
    // `reduce_damage` the binding's `mitigate` uses, half-hearts off the fight, and a death
    // through the same finish a blow takes.
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        if (body->dead) continue;
        const VoxelEngine::DamageEvents damage = body->sim.consume_damage_events();
        if (damage.health_delta <= 0.0f) continue;
        VoxelEngine::DamageSource source;
        source.kind = VoxelEngine::DamageKind::Generic;
        source.amount = damage.health_delta;
        VoxelEngine::DamageInputs inputs;
        inputs.armor_points = body->attributes->armor;
        const float cost =
            VoxelEngine::reduce_damage(damage.health_delta, source, inputs).total;
        const VoxelEngine::mob_loop::HitResult hit =
            VoxelEngine::mob_loop::take_player_hit(body->fight, cost);
        std::printf("[v1] mob: %s hurt by the world for %.1f (%.1f through armor %.1f): "
                    "%.1f -> %.1f%s\n",
                    body->name.c_str(), static_cast<double>(damage.health_delta),
                    static_cast<double>(cost), static_cast<double>(body->attributes->armor),
                    static_cast<double>(hit.before), static_cast<double>(hit.after),
                    hit.died ? ", it dies" : "");
        std::fflush(stdout);
        if (hit.died) finish_death(*body, drops);
    }

    std::vector<MobBody*> live;
    live.reserve(bodies_.size());
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        if (!body->dead) live.push_back(body.get());
    }
    if (live.empty()) {
        asleep_now_ = 0;
        torches_now_ = 0;
        // No crowd, no ranking to go stale: the next body in refreshes the cutoff itself.
        cutoff_accum_ = 0.2;
        return;
    }

    // One walk for every distance the crowd needs: the sleep policy's ranking and the cutoff both
    // read these numbers, so they are computed once. The game's measure is the player NODE's
    // position -- the feet, `PlayerController.get_global_position` -- in three dimensions
    // (`Vector3::distance_to`), not the camera eye flattened to a plane.
    const farlands::Vec3 anchor = player_ != nullptr ? player_->position() : eye;
    const bool has_player = player_ != nullptr;
    std::vector<float> distances(live.size(), 0.0f);
    std::vector<farlands::Vec3> feet(live.size());
    for (size_t i = 0; i < live.size(); ++i) {
        feet[i] = live[i]->sim.get_position();
        if (!has_player) continue;
        const double dx = static_cast<double>(feet[i].x - anchor.x);
        const double dy = static_cast<double>(feet[i].y - anchor.y);
        const double dz = static_cast<double>(feet[i].z - anchor.z);
        distances[i] = static_cast<float>(std::sqrt(dx * dx + dy * dy + dz * dz));
    }

    // The game's `MobSleep::run` re-ranks its cutoff every `kCutoffEvery` runs -- twelve at
    // 60 Hz, five times a second -- and ranks against the last answer between refreshes. V1
    // refreshes on the same clock: the distances are still walked every frame, the nth-nearest
    // is not. With `kCutoffBudget` 0 the answer is INF and the ranking never binds; the cadence
    // stays so a configured budget would behave the same.
    cutoff_accum_ += delta;
    float cutoff = cutoff_;
    if (cutoff_accum_ >= 0.2) {
        cutoff_accum_ -= 0.2;
        cutoff = VoxelEngine::sleep_cutoff(
            distances.data(), static_cast<int>(distances.size()), kCutoffBudget);
        cutoff_ = cutoff;
    }

    // The game's speed is the tick velocity's full length (`get_velocity().length()`), three
    // dimensions, in the sim's own per-tick units: `goblin_sleep.cpp` compares the raw length
    // against kSleepStillSpeed with no tick-rate scaling, so neither does this.
    std::vector<float> speeds(live.size(), 0.0f);
    std::vector<bool> busy(live.size(), false);
    std::vector<bool> on_ground(live.size(), false);
    for (size_t i = 0; i < live.size(); ++i) {
        // `sleep_parked`'s own three refusals: a route being walked, a plan still out
        // (`job_ != 0`), or an enemy. A body waiting on an answer is not parked.
        busy[i] = live[i]->has_target || live[i]->route_at < live[i]->route.size() ||
                  live[i]->route_job != 0;
        on_ground[i] = live[i]->sim.is_on_floor();
        const farlands::Vec3 velocity = live[i]->sim.get_velocity();
        speeds[i] = static_cast<float>(
            std::sqrt(static_cast<double>(velocity.x) * velocity.x +
                      static_cast<double>(velocity.y) * velocity.y +
                      static_cast<double>(velocity.z) * velocity.z));
    }

    VoxelEngine::SleepKnobs knobs;
    std::vector<VoxelEngine::SleepSlot> slots(live.size());

    GroundContext context;
    context.map = &map;
    context.feet = &feet;
    VoxelEngine::SleepWorld world;
    world.ctx = &context;
    world.ground_solid = &ground_solid;

    // The pass is a physics-frame call in the game: eight wake slots a run, twelve-run cutoff
    // cadence, timers counting physics delta. V1 accumulates the same 60 Hz clock and runs the
    // whole ticks the frame earned; a frame-rate change cannot become a wake-rate change. The
    // policy's own accumulators ride on `body->sleep`, written back below, so a second tick
    // continues where the first left off rather than restarting the clocks.
    // The debt is capped at the engine's own physics catch-up (`max_physics_steps_per_frame`,
    // eight): Godot runs this once per physics tick and never owes more than that a frame,
    // so a hitch cannot spend thirty wake budgets and half a minute of park timers at once.
    sleep_accum_ = std::min(sleep_accum_ + delta, 8.0 * kSleepStep);
    int32_t sleep_ticks = 0;
    while (sleep_accum_ >= kSleepStep) {
        sleep_accum_ -= kSleepStep;
        ++sleep_ticks;
    }
    if (sleep_ticks > 0) {
        std::vector<VoxelEngine::SleepResult> results(live.size());
        int32_t woke = 0;
        for (int32_t tick = 0; tick < sleep_ticks; ++tick) {
            for (size_t i = 0; i < live.size(); ++i) {
                VoxelEngine::SleepSlot& slot = slots[i];
                slot = live[i]->sleep;
                slot.busy = busy[i];
                slot.on_ground = on_ground[i];
                slot.distance = distances[i];
                slot.speed = speeds[i];
            }
            int32_t wake_left = knobs.wake_slots_per_frame;
            VoxelEngine::run_sleep(slots.data(), static_cast<int>(slots.size()),
                                   static_cast<float>(kSleepStep), knobs, has_player, cutoff,
                                   &world, &wake_left, results.data());
            int32_t asleep = 0;
            for (size_t i = 0; i < live.size(); ++i) {
                MobBody& body = *live[i];
                body.sleep = slots[i];
                if (results[i].change == VoxelEngine::SleepChange::kPark) {
                    body.asleep = true;
                    // A parked body holds no speed: the pose reads it, and a body drawn running
                    // on the spot behind a wall is the one thing a park must not look like.
                    body.speed = 0.0;
                    // `set_asleep(true)`'s own tail (`goblin_sleep.cpp`): a stare does not
                    // survive sleep -- the look, its hold and the watch on the player reset,
                    // and the head's limits go to rest so the settle ease walks it home. An
                    // errand's own state (looting, the pile's id) is NOT cleared: the game
                    // keeps it, and the errand resumes or expires on the wake.
                    body.looking = false;
                    body.look_ticks = 0;
                    body.gazing = false;
                    body.gaze_ticks = 0;
                    body.head.limit_yaw = 0.0;
                    body.head.limit_pitch = 0.0;
                    // The ground probe's period starts staggered, not in step (`set_asleep`'s
                    // `randf() * kSleepSupportEvery`): a parked crowd must not all probe the
                    // same frame.
                    body.sleep.support = static_cast<float>(
                        std::uniform_real_distribution<double>(0.0, knobs.support_every)(rng_));
                } else if (results[i].change == VoxelEngine::SleepChange::kWake) {
                    body.asleep = false;
                    ++woke;
                }
                if (body.asleep) ++asleep;
            }
            asleep_now_ = asleep;
        }
        // The wake half of the sleep evidence: a park was watched, a wake never printed.
        // One line per frame that woke anyone, like the push line's own once-per-frame.
        if (woke > 0) {
            std::printf("[v1] crowd: %d bodies woke\n", woke);
            std::fflush(stdout);
        }
    }

    // The push solve: every pair that touches, in one call, summed into one delta a body. The
    // crowd separates from itself here, and from the player, who is one of the bodies (see below).
    std::vector<VoxelEngine::PushBody> push_bodies;
    push_bodies.reserve(live.size() + 1);
    // Every live body is in the solve, parked ones included: the game's `solve` lists every
    // registered sim and skips a parked one only as a MOVER -- it still stands in the way and
    // shoves the awake bodies around it. Excluding it here was a ghost mob others walked
    // through. `-1` is the player, as before.
    std::vector<int32_t> push_index;
    for (size_t i = 0; i < live.size(); ++i) {
        VoxelEngine::PushBody body;
        body.feet = feet[i];
        body.size = VoxelEngine::PlayerSim::STANDING_SIZE;
        push_bodies.push_back(body);
        push_index.push_back(static_cast<int32_t>(i));
    }
    if (player_ != nullptr && !player_->dead()) {
        VoxelEngine::PushBody body;
        body.feet = player_->position();
        body.size = VoxelEngine::PlayerSim::STANDING_SIZE;
        push_bodies.push_back(body);
        push_index.push_back(-1);
    }
    // The game's shove runs once a 20 Hz tick (`MobCrowd::push_tick`, from the build's own
    // `_physics_process`), not once a frame. Applying it every frame made the collision three
    // times too strong at 60 fps and about seven at 144; the clock below is the tick's.
    // Capped the way the game's `solve_accum_` is -- one period plus this frame, debt discarded
    // -- so a hitch cannot owe twenty pushes at once.
    push_accum_ = std::min(push_accum_ + delta,
                           VoxelEngine::mob_loop::kTickSeconds + delta);
    int32_t push_ticks = 0;
    while (push_accum_ >= VoxelEngine::mob_loop::kTickSeconds) {
        push_accum_ -= VoxelEngine::mob_loop::kTickSeconds;
        ++push_ticks;
    }
    if (push_bodies.size() > 1 && push_ticks > 0) {
        std::vector<farlands::Vec3> deltas(push_bodies.size());
        int32_t pushed = 0;
        double largest = 0.0;
        size_t largest_at = push_bodies.size();
        for (int32_t tick = 0; tick < push_ticks; ++tick) {
            VoxelEngine::push_apart_all(push_bodies.data(), push_bodies.size(), deltas.data(),
                                        deltas.size());
            pushed = 0;
            largest = 0.0;
            largest_at = push_bodies.size();
            for (size_t i = 0; i < deltas.size(); ++i) {
                if (deltas[i].x == 0.0f && deltas[i].z == 0.0f) continue;
                const double magnitude = std::hypot(static_cast<double>(deltas[i].x),
                                                    static_cast<double>(deltas[i].z));
                if (magnitude > largest) {
                    largest = magnitude;
                    largest_at = i;
                }
                if (push_index[i] < 0) {
                    // The player's own share, through the sim's push.
                    player_->push(deltas[i]);
                    ++pushed;
                    continue;
                }
                // A parked body is an obstacle, not a mover (`MobCrowd::solve`'s own skip):
                // its delta is computed so it shoves the awake ones, and it is not moved.
                if (live[static_cast<size_t>(push_index[i])]->asleep) continue;
                live[static_cast<size_t>(push_index[i])]->sim.push(deltas[i]);
                ++pushed;
            }
        }
        // The body the largest push was against: the nearest other box, which is the one it is
        // standing in. `-1` on `largest_at` means nothing was pushed at all.
        int32_t against = -1;
        if (largest_at < push_bodies.size()) {
            double nearest = 1.0e9;
            for (size_t i = 0; i < push_bodies.size(); ++i) {
                if (i == largest_at) continue;
                const double gap = std::hypot(
                    static_cast<double>(push_bodies[i].feet.x - push_bodies[largest_at].feet.x),
                    static_cast<double>(push_bodies[i].feet.z - push_bodies[largest_at].feet.z));
                if (gap < nearest) {
                    nearest = gap;
                    against = push_index[i];
                }
            }
        }
        // One line when a push STARTS, with the frame's own numbers: a pressed crowd pushes every
        // frame, and a line a frame is a flood rather than evidence. A crowd that separates and
        // presses again says so again.
        if (pushed > 0 && largest > 0.0) {
            if (!pushing_) {
                pushing_ = true;
                if (against >= 0) {
                    std::printf("[v1] crowd: pushed %d of %d apart (largest %.3f blocks, body %d "
                                "against body %d)\n",
                                pushed, static_cast<int>(push_bodies.size()), largest,
                                push_index[largest_at], against);
                } else {
                    std::printf("[v1] crowd: pushed %d of %d apart (largest %.3f blocks, body %d "
                                "against the player)\n",
                                pushed, static_cast<int>(push_bodies.size()), largest,
                                push_index[largest_at]);
                }
                std::fflush(stdout);
            }
        } else {
            pushing_ = false;
        }
    } else if (push_bodies.size() <= 1) {
        pushing_ = false;
    }

    // The torches: a body whose offhand is an item packs one light at its own chest. V1's chunk
    // shader has no entity-light uniform, so the light is the carrier's own faces and the line --
    // the pool it would throw on the ground is the part this port does not have.
    int32_t torches = 0;
    for (MobBody* body : live) {
        body->carried_light = 0.0f;
        if (body->offhand <= 0) continue;
        const farlands::Vec3 at = body->sim.get_position();
        const VoxelEngine::EntityLight light = VoxelEngine::pack_entity_light(
            at.x, at.y + 1.0f, at.z, 14, 1.0f, 0.86f, 0.55f);
        body->carried_light = light.r;
        ++torches;
    }
    torches_now_ = torches;

    if (!crowd_reported_) {
        crowd_reported_ = true;
        std::printf("[v1] crowd: %d bodies, cutoff budget %d, cutoff %.1f blocks, wake budget "
                    "%d, %d torches, %d route answers this frame\n",
                    static_cast<int>(live.size()), kCutoffBudget,
                    static_cast<double>(cutoff), knobs.wake_slots_per_frame, torches,
                    route_drained_);
        std::fflush(stdout);
    }
}

} // namespace detail
} // namespace vk1
