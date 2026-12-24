// V1's mob swing: the player's attack path -- the aim ray, the hit, the knockback and the
// anger it spreads. Split from vk_mob_fight.cpp at the line cap; the body's own 20 Hz
// decision stays there. See vk_mobs.hpp.

#include "src/client/mobs/vk_mobs.hpp"

#include "core/mob_behavior.hpp"
#include "engine/player_damage.hpp"
#include "src/client/render/vk_scene.hpp"

#include <cmath>
#include <cstdio>
#include <random>

namespace vk1 {
namespace detail {
namespace {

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

bool MobSim::aimed(const Camera& camera, double reach) const {
    return aimed_at(camera, reach) >= 0.0f;
}

float MobSim::aimed_at(const Camera& camera, double reach) const {
    float forward[3] = {0.0f, 0.0f, -1.0f};
    camera_forward(camera, forward);
    const farlands::Vec3 origin{camera.x, camera.y, camera.z};
    const farlands::Vec3 direction{forward[0], forward[1], forward[2]};
    float nearest = -1.0f;
    for (const std::unique_ptr<MobBody>& body : bodies_) {
        if (body->dead) continue;
        const float at = ray_body(origin, direction, body->drawn_position(),
                                  body->attributes->height);
        if (at < 0.0f || at > static_cast<float>(reach)) continue;
        if (nearest < 0.0f || at < nearest) nearest = at;
    }
    return nearest;
}

float MobSim::player_swing(const Camera& camera, double reach, float half_hearts,
                         const farlands::Vec3& extra) {
    float forward[3] = {0.0f, 0.0f, -1.0f};
    camera_forward(camera, forward);
    const farlands::Vec3 origin{camera.x, camera.y, camera.z};
    const farlands::Vec3 direction{forward[0], forward[1], forward[2]};
    MobBody* nearest = nullptr;
    float nearest_at = 0.0f;
    for (const std::unique_ptr<MobBody>& body : bodies_) {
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

void MobSim::provoke(MobBody& struck, const farlands::Vec3& attacker, bool died) {
    if (died) return;
    const VoxelEngine::BehaviorProfile* own =
        VoxelEngine::BehaviorRegistry::get_instance().for_mob(struck.name);
    if (own == nullptr) return;
    const farlands::Vec3 here = struck.sim.get_position();
    const float shout = own->shout_radius(struck.attributes->alert_box);
    const bool shouts = VoxelEngine::BehaviorPolicy::idle(*own).shout;
    for (const std::unique_ptr<MobBody>& other : bodies_) {
        if (other->dead) continue;
        MobBody& body = *other;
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
