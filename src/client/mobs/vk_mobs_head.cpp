// A mob's body turn and head look. See vk_mobs_head.hpp for the rule and where its numbers came
// from; this file is the arithmetic and the per-tick look decision (`MobSim::update_look`,
// moved out of vk_mobs_drive.cpp when that file reached the line cap).

#include "src/client/mobs/vk_mobs_head.hpp"

#include "src/client/mobs/vk_mobs.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

namespace vk1 {
namespace detail {
namespace mob_head {
namespace {

constexpr double kPi = 3.14159265358979323846;
// Below this horizontal pace (blocks a tick) the sim's velocity is drift or a
// press against a wall, and the wish is the better answer for which way the
// body means to face.
constexpr double kFaceSpeedMin = 0.02;

} // namespace

double yaw_to(const farlands::Vec3& from, const farlands::Vec3& look) noexcept {
    const double dx = static_cast<double>(look.x) - static_cast<double>(from.x);
    const double dz = static_cast<double>(look.z) - static_cast<double>(from.z);
    if (std::fabs(dx) < 1.0e-6 && std::fabs(dz) < 1.0e-6) return 0.0;
    // The model's front is -Z, and this is the SAME convention the body's sim is given
    // (`vk_mobs_drive.cpp`: `input.yaw = atan2(wish.x, -wish.z)`), so a part and the movement can
    // never disagree about which way the body faces. A target straight ahead is 0 and one to the
    // model's right (its +X) is +pi/2, which `turn_yaw` maps the front onto.
    return std::atan2(dx, -dz);
}

double pitch_to(const farlands::Vec3& from, const farlands::Vec3& look) noexcept {
    const double dx = static_cast<double>(look.x) - static_cast<double>(from.x);
    const double dy = static_cast<double>(look.y) - static_cast<double>(from.y);
    const double dz = static_cast<double>(look.z) - static_cast<double>(from.z);
    const double flat = std::hypot(dx, dz);
    if (flat < 1.0e-6 && std::fabs(dy) < 1.0e-6) return 0.0;
    return std::atan2(dy, flat);
}

double shortest_arc(double from, double to) noexcept {
    double delta = std::fmod(to - from + kPi, 2.0 * kPi);
    if (delta < 0.0) delta += 2.0 * kPi;
    return delta - kPi;
}

double step_toward(double current, double want, double per_tick) noexcept {
    const double delta = shortest_arc(current, want);
    if (std::fabs(delta) <= per_tick) return want;
    return current + (delta > 0.0 ? per_tick : -per_tick);
}

bool is_head_part(const std::string& name) noexcept {
    // The goblin's file names the head and then its four features separately (`Goblin.obj`:
    // head, ear, ear, chin, nose, nose). A part that is not one of those turns with the body only.
    return name == "head" || name == "ear" || name == "chin" || name == "nose" ||
           name == "hat" || name == "jaw";
}

farlands::Vec3 turn_yaw(const farlands::Vec3& point, double yaw) noexcept {
    if (yaw == 0.0) return point;
    // A positive yaw turns the model's front (-Z) toward its own +X, which is the sim's own yaw.
    const double c = std::cos(yaw);
    const double s = std::sin(yaw);
    return farlands::Vec3{static_cast<float>(static_cast<double>(point.x) * c -
                                             static_cast<double>(point.z) * s),
                          point.y,
                          static_cast<float>(static_cast<double>(point.x) * s +
                                             static_cast<double>(point.z) * c)};
}

farlands::Vec3 turn_yaw_about(const farlands::Vec3& point, double yaw,
                              const farlands::Vec3& joint) noexcept {
    if (yaw == 0.0) return point;
    const farlands::Vec3 offset{point.x - joint.x, point.y - joint.y, point.z - joint.z};
    const farlands::Vec3 turned = turn_yaw(offset, yaw);
    return farlands::Vec3{joint.x + turned.x, joint.y + turned.y, joint.z + turned.z};
}

farlands::Vec3 turn_pitch_about(const farlands::Vec3& point, double pitch,
                                const farlands::Vec3& joint) noexcept {
    if (pitch == 0.0) return point;
    // About the model's right (X): a positive pitch lifts the front, which is -Z, so it moves -Z
    // toward -Y... the sign is the limb swing's own (`mob_rig::turn_about_x`), and a head looking
    // UP has to end up above the neck, so the front goes up: y = y cos - z sin, z = y sin + z cos
    // with the model's front at -Z gives an upward front for a positive angle.
    const double c = std::cos(pitch);
    const double s = std::sin(pitch);
    const double y = static_cast<double>(point.y) - static_cast<double>(joint.y);
    const double z = static_cast<double>(point.z) - static_cast<double>(joint.z);
    return farlands::Vec3{point.x,
                          static_cast<float>(static_cast<double>(joint.y) + y * c - z * s),
                          static_cast<float>(static_cast<double>(joint.z) + y * s + z * c)};
}

} // namespace mob_head

void MobSim::ease_turned(MobBody& body, double delta) {
    // The body's turn eases on the drawn frame, not once per tick: `goblin_frame.cpp`'s
    // `turn`, 0.3 of the rest per tick blended by this frame's share of one.
    const double blend = std::clamp(
        1.0 - std::pow(1.0 - mob_head::kTurnEase, delta * VoxelEngine::mob_rig::kTickRate),
        0.0, 1.0);
    body.facing = std::remainder(
        body.facing + mob_head::shortest_arc(body.facing, body.facing_target) * blend,
        6.283185307179586);
    // The head's own frame ease, the game's `turn_head` / `crowd_frame` neck: the step clock
    // turns `step_yaw`/`step_pitch` at most `kHeadTurnPerTick` every 0.05 s toward the tick's
    // clamped target, then the drawn turn eases onto that step at `1 - exp(-delta / ease)` --
    // quick while a look is held and gentle on the way back to rest.
    body.head.accum += delta;
    int32_t steps = 0;
    while (body.head.accum >= mob_head::kHeadStepSeconds) {
        body.head.accum -= mob_head::kHeadStepSeconds;
        ++steps;
    }
    if (steps > 0) {
        const double turn = mob_head::kTurnPerTick * static_cast<double>(steps);
        body.head.step_yaw =
            mob_head::step_toward(body.head.step_yaw, body.head.limit_yaw, turn);
        body.head.step_pitch =
            mob_head::step_toward(body.head.step_pitch, body.head.limit_pitch, turn);
    }
    const double head_ease =
        1.0 - std::exp(-delta / (body.looking ? mob_head::kHeadDrawEase
                                              : mob_head::kHeadRestEase));
    body.head.yaw += mob_head::shortest_arc(body.head.yaw, body.head.step_yaw) * head_ease;
    body.head.pitch += (body.head.step_pitch - body.head.pitch) * head_ease;
}

void MobSim::update_look(MobBody& body, const farlands::Vec3& eye, bool look_at_player) {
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
    // not stepped once per tick. A body with nowhere to walk keeps the facing it had -- unless
    // its head is on something, in which case the body is dragged round after it, but never
    // more than kBodyMaxYaw off (`_advance_ticks`' own clamp). What it walks at is the sim's
    // own velocity once the body is really moving: the wish is only the intent, and a corner
    // press or a wall slide leaves it aimed into the block the body is sliding along.
    const farlands::Vec3 vel = body.sim.get_velocity();
    const double vel_flat =
        std::hypot(static_cast<double>(vel.x), static_cast<double>(vel.z));
    farlands::Vec3 face = body.wish;
    if (vel_flat > mob_head::kFaceSpeedMin) {
        face = farlands::Vec3{static_cast<float>(vel.x / vel_flat), 0.0f,
                              static_cast<float>(vel.z / vel_flat)};
    }
    const bool have_walk =
        std::hypot(static_cast<double>(face.x), static_cast<double>(face.z)) > 1.0e-3;
    if (have_walk) {
        body.facing_target =
            std::atan2(static_cast<double>(face.x), -static_cast<double>(face.z));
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
