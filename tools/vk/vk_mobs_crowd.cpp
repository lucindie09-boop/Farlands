// The crowd's pass: one walk over every body, the sleep policy, the push solve, the torches and
// the route budget. See `src/engine/sleep_policy.hpp`, `src/engine/entity_push.hpp` and
// `src/render/entity_lights.hpp` for the rules; this file is the adapter that feeds them.
//
// Before this pass V1 had no crowd: every body ran its own distance test, its own route and its
// own physics, and two bodies in one place were two silhouettes. The rules already existed in
// `src/engine` with their own tests; what was missing was a caller. This is that caller, and the
// one line it prints says what the crowd cost and what it parked.

#include "tools/vk/vk_mobs.hpp"

#include "core/block_types.hpp"
#include "core/mob_rig.hpp"
// The player is a body in the push solve, so this file needs its whole type and not the
// forward declaration `vk_mobs.hpp` carries.
#include "tools/vk/vk_player.hpp"
#include "engine/entity_push.hpp"
#include "engine/sleep_policy.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// How many bodies the crowd keeps awake at once. The game's own `MobCrowd::kSleepBudget` is
// twenty-four -- the number of bodies allowed inside the cutoff at once -- and this is the same
// line: a crowd a player can see move without every one of thirty bodies paying for a route.
constexpr int32_t kAwakeBudget = 24;
// How many route plans the whole crowd may start in one frame. A plan is a bounded Dijkstra, so
// the budget is what keeps a summon of twenty from stalling the frame that summoned them.
constexpr int32_t kRoutesPerFrame = 2;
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
    return static_cast<VoxelEngine::BlockID>(context->map->get_block_world(x, y, z)) !=
           VoxelEngine::BlockIDs::AIR;
}

} // namespace

bool Mobs::route_budget_left() {
    if (route_budget_ <= 0) return false;
    --route_budget_;
    ++route_drained_;
    return true;
}

float Mobs::nearest_distance(const farlands::Vec3& eye) const {
    float nearest = 0.0f;
    bool any = false;
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (body->dead) continue;
        const farlands::Vec3 at = body->sim.get_position();
        const float distance = static_cast<float>(
            std::hypot(static_cast<double>(at.x - eye.x), static_cast<double>(at.z - eye.z)));
        if (!any || distance < nearest) nearest = distance;
        any = true;
    }
    return any ? nearest : 0.0f;
}

int32_t Mobs::asleep_count() const {
    int32_t asleep = 0;
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (!body->dead && body->asleep) ++asleep;
    }
    return asleep;
}

void Mobs::crowd_step(const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye, double delta) {
    // The map the draw shades from, kept for the same reason `drive` keeps it: the crowd is the
    // last thing to see this frame's world before the frame is recorded.
    map_ = &map;
    // This frame's route budget, shared by every body: reset here, spent in `step_body`.
    route_budget_ = kRoutesPerFrame;
    route_drained_ = 0;

    std::vector<Body*> live;
    live.reserve(bodies_.size());
    for (const std::unique_ptr<Body>& body : bodies_) {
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

    // The game's `refresh_cutoff` runs every kCutoffEvery physics frames -- twelve at 60 Hz,
    // five times a second -- and ranks against the last answer between refreshes. V1 refreshes
    // on the same clock: the distances are still walked every frame, the nth-nearest is not.
    cutoff_accum_ += delta;
    float cutoff = cutoff_;
    if (cutoff_accum_ >= 0.2) {
        cutoff_accum_ -= 0.2;
        cutoff = VoxelEngine::sleep_cutoff(
            distances.data(), static_cast<int>(distances.size()), kAwakeBudget);
        cutoff_ = cutoff;
    }

    // The game's speed is the tick velocity's full length (`get_velocity().length()`), three
    // dimensions: a body in the air is not still, however flat its wish was.
    std::vector<float> speeds(live.size(), 0.0f);
    std::vector<bool> busy(live.size(), false);
    std::vector<bool> on_ground(live.size(), false);
    for (size_t i = 0; i < live.size(); ++i) {
        busy[i] = live[i]->has_target || live[i]->route_at < live[i]->route.size();
        on_ground[i] = live[i]->sim.is_on_floor();
        const farlands::Vec3 velocity = live[i]->sim.get_velocity();
        speeds[i] = static_cast<float>(
            std::sqrt(static_cast<double>(velocity.x) * velocity.x +
                      static_cast<double>(velocity.y) * velocity.y +
                      static_cast<double>(velocity.z) * velocity.z) *
            VoxelEngine::mob_rig::kTickRate);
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
    sleep_accum_ += delta;
    int32_t sleep_ticks = 0;
    while (sleep_accum_ >= kSleepStep) {
        sleep_accum_ -= kSleepStep;
        ++sleep_ticks;
    }
    if (sleep_ticks > 0) {
        std::vector<VoxelEngine::SleepResult> results(live.size());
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
                Body& body = *live[i];
                body.sleep = slots[i];
                if (results[i].change == VoxelEngine::SleepChange::kPark) {
                    body.asleep = true;
                    // A parked body holds no speed: the pose reads it, and a body drawn running
                    // on the spot behind a wall is the one thing a park must not look like.
                    body.speed = 0.0;
                } else if (results[i].change == VoxelEngine::SleepChange::kWake) {
                    body.asleep = false;
                }
                if (body.asleep) ++asleep;
            }
            asleep_now_ = asleep;
        }
    }

    // The push solve: every pair that touches, in one call, summed into one delta a body. The
    // crowd separates from itself here, and from the player, who is one of the bodies (see below).
    std::vector<VoxelEngine::PushBody> push_bodies;
    push_bodies.reserve(live.size() + 1);
    // `-1` is the player. The player IS a body in this solve -- `entity_push.hpp` says so: "the
    // player is a body in the list rather than a special case" -- and a mob that walks into them
    // has to be pushed off rather than sharing their cell. Their own share of the delta goes
    // through `PlayerBody::push`, which is the sim's own `push` (the entity half of a body's
    // motion), so the player is leaned on by the pack exactly as the pack is by the player.
    std::vector<int32_t> push_index;
    for (size_t i = 0; i < live.size(); ++i) {
        if (live[i]->asleep) continue;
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
    push_accum_ += delta;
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
    for (Body* body : live) {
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
        std::printf("[v1] crowd: %d bodies, awake budget %d, cutoff %.1f blocks, wake budget %d, "
                    "%d torches, %d routes a frame\n",
                    static_cast<int>(live.size()), kAwakeBudget,
                    static_cast<double>(cutoff), knobs.wake_slots_per_frame, torches,
                    kRoutesPerFrame);
        std::fflush(stdout);
    }
}

} // namespace detail
} // namespace vk1
