// The V1 player body: input in, the shared `PlayerSim` in the middle, an eye out.
//
// See vk_player.hpp for why this is not a second implementation of the movement.

#include "src/client/player/vk_player.hpp"

#include "src/client/base/vk_actions.hpp"

#include "core/block_types.hpp"
#include "engine/collision_resolver.hpp"

#include "src/client/base/vk_window.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

// The camera's forward on the ground plane, from yaw alone.
//
// The same convention `camera_axes` uses (yaw 0 looks down -Z, yaw grows toward +X),
// repeated here because only its two XZ terms are wanted and the pitch must not
// shorten a walk: looking at the sky does not slow you down either.
farlands::Vec3 forward_xz(float yaw) {
    return farlands::Vec3{std::sin(yaw), 0.0f, -std::cos(yaw)};
}

// Right is the camera's right, on the ground plane.
farlands::Vec3 right_xz(float yaw) {
    return farlands::Vec3{std::cos(yaw), 0.0f, std::sin(yaw)};
}

} // namespace

PlayerBody::PlayerBody() = default;

void PlayerBody::reset_sim(const farlands::Vec3& feet) {
    sim_.reset(feet);
    // The sim's reset clears its own hurt window; V1's mirror goes with it, and its
    // tick ledger starts over with the sim's count -- left ahead, the window would
    // never tick down again and every later hit would be judged against a stale
    // `largest`, which is the invulnerability a respawn used to leave behind.
    window_ = VoxelEngine::mob_hurt::Window{};
    window_tick_ = 0;
}

void PlayerBody::spawn(const farlands::Vec3& feet) {
    reset_sim(feet);
    rendered_eye_height_ = VoxelEngine::PlayerSim::STANDING_EYE;
    jump_prev_ = false;
    hurt_push_local_ = farlands::Vec3{};
    spawned_ = true;
    // Where a death sends the body back to, which is where it was put.
    spawn_point_ = feet;
}

void PlayerBody::teleport(const farlands::Vec3& feet) {
    reset_sim(feet);
    rendered_eye_height_ = VoxelEngine::PlayerSim::STANDING_EYE;
    jump_prev_ = false;
    spawned_ = true;
}

bool PlayerBody::spawn_on_ground(const VoxelEngine::ChunkMap& map,
                                 VoxelEngine::CollisionResolver& resolver, float x, float z) {
    // Down one block at a time from the top of the world: the highest solid cell in the
    // column is the ground, and anything below it is fill. A chunk that has not arrived
    // reads as AIR, so a column in a world that is still filling finds no ground -- the
    // caller asks again next frame rather than dropping the body in. `x`/`z` are the feet
    // themselves, not a column to centre in: the spawn drops the feet at exactly
    // (0, y+1, 0), so the body straddles the four columns around the origin.
    const int32_t block_x = static_cast<int32_t>(std::floor(x));
    const int32_t block_z = static_cast<int32_t>(std::floor(z));
    constexpr int32_t kTop = VoxelEngine::WORLD_HEIGHT_Y - 1;
    for (int32_t y = kTop; y > 0; --y) {
        const auto id =
            static_cast<VoxelEngine::BlockID>(map.get_block_world(block_x, y, block_z));
        if (id == VoxelEngine::BlockIDs::AIR) continue;
        // Up from the cell the scan named until the standing box is clear. Four tries
        // covers a one-block ledge; past that the body is under a cave roof, so it
        // starts anyway and the resolver pushes it out the way a landing would.
        for (int32_t lift = 1; lift <= 4; ++lift) {
            // A hair above the block's top face: feet exactly at the surface touch the
            // cell below on all three axes, and the resolver calls that a collision in
            // X and Z as well as Y -- which left the body unable to walk at all.
            const farlands::Vec3 feet{x, static_cast<float>(y + lift) + 0.02f, z};
            const farlands::Aabb box(feet, VoxelEngine::PlayerSim::STANDING_SIZE);
            if (lift == 4 || !resolver.is_aabb_solid(box)) {
                reset_sim(feet);
                spawned_ = true;
                spawn_point_ = feet;
                return true;
            }
        }
    }
    // No ground yet: the caller asks again next frame. Dropping the body in at a guessed
    // height here instead is what made the first version fall through a world that had
    // not arrived.
    return false;
}

const char* PlayerBody::state_name() const {
    switch (sim_.get_state()) {
        case VoxelEngine::MoveState::WALKING: return "walking";
        case VoxelEngine::MoveState::SPRINTING: return "sprinting";
        case VoxelEngine::MoveState::SNEAKING: return "sneaking";
        case VoxelEngine::MoveState::AIRBORNE: return "airborne";
    }
    return "unknown";
}

int32_t PlayerBody::mob_hit(float half_hearts, const farlands::Vec3& attacker) {
    const int32_t taken = hurt(half_hearts);
    // The shove rides on the hit, not beside it: `PlayerSim::shove` is the body's own knockback
    // (its direction is away from the attacker on the flat, its hop is the vertical), so a hit
    // the chain refused never reaches it. The extra velocity is empty -- a mob has no sprint.
    if (taken > 0) {
        sim_.shove(attacker, farlands::Vec3{});
    }
    return taken;
}

int32_t PlayerBody::hurt(float half_hearts, VoxelEngine::DamageKind kind) {
    VoxelEngine::DamageSource source;
    source.kind = kind;
    source.amount = half_hearts;

    // The window first: the amount it compares is the difficulty-scaled one, and inside the
    // first half only a bigger hit lands, by its excess.
    const float scaled = VoxelEngine::scale_by_difficulty(half_hearts, 2);
    const VoxelEngine::mob_hurt::Resolution registered =
        VoxelEngine::mob_hurt::resolve(window_, scaled);
    if (!registered.lands) {
        // Not a mistake to report as damage: the hit was inside the body's own window.
        std::printf("[v1] health: the hit for %.1f is refused, the hurt window has %d ticks left\n",
                    static_cast<double>(half_hearts), window_.resist_ticks);
        std::fflush(stdout);
        return 0;
    }

    // Through the shared damage chain: blocking, armor (this body's points), resistance,
    // protection, absorption. No potion, no shield, which is what a fresh body has.
    const float health_delta = VoxelEngine::mob_hurt::hurt_body(window_, source, armor_points_);
    const int32_t taken = static_cast<int32_t>(std::lround(health_delta));
    const int32_t before = health_;
    health_ = std::max(0, health_ - taken);
    if (armor_points_ > 0.0f) {
        std::printf("[v1] health: took %.1f of %.1f half-hearts through %.0f armor points, "
                    "%d of %d left\n",
                    static_cast<double>(health_delta), static_cast<double>(half_hearts),
                    static_cast<double>(armor_points_), health_, farlands::ui::vitals::kMaxHealth);
    } else {
        std::printf("[v1] health: took %.1f of %.1f half-hearts, %d of %d left\n",
                    static_cast<double>(health_delta), static_cast<double>(half_hearts), health_,
                    farlands::ui::vitals::kMaxHealth);
    }
    if (health_ <= 0 && before > 0) {
        const farlands::Vec3 at = position();
        std::printf("[v1] health: the body died at %.2f,%.2f,%.2f, 0 of %d half-hearts\n",
                    static_cast<double>(at.x), static_cast<double>(at.y),
                    static_cast<double>(at.z), farlands::ui::vitals::kMaxHealth);
        // The inventory is kept on death, so there is nothing here to clear, drop or hand
        // to another body.
    }
    std::fflush(stdout);
    return before - health_;
}

void PlayerBody::respawn() {
    health_ = farlands::ui::vitals::kMaxHealth;
    // `reset` puts the body back with no velocity: the same call the spawn uses.
    reset_sim(spawn_point_);
    rendered_eye_height_ = VoxelEngine::PlayerSim::STANDING_EYE;
    jump_prev_ = false;
    hurt_push_local_ = farlands::Vec3{};
    ++respawns_;
    std::printf("[v1] player: respawned at %.2f,%.2f,%.2f, %d of %d half-hearts, %d respawn%s\n",
                static_cast<double>(spawn_point_.x), static_cast<double>(spawn_point_.y),
                static_cast<double>(spawn_point_.z), health_, farlands::ui::vitals::kMaxHealth,
                respawns_, respawns_ == 1 ? "" : "s");
    std::fflush(stdout);
}

void PlayerBody::step(const ActionMap& actions, float yaw, double delta, Camera& camera,
                      VoxelEngine::CollisionResolver& resolver, float speed_multiplier) {
    // A body with no ground under it yet has nowhere to be: it waits rather than
    // falls through the world that is still filling.
    if (!spawned_) return;

    const farlands::Vec3 forward = forward_xz(yaw);
    const farlands::Vec3 right = right_xz(yaw);

    // The wish direction is the camera-relative one the sim expects already
    // normalised, so a diagonal is not faster than a straight line. Both axes at
    // once would be 1.41 blocks of input otherwise.
    farlands::Vec3 wish;
    const auto has = [&actions](Action action) { return actions.down(action); };
    const float ahead = (has(Action::kMoveForward) ? 1.0f : 0.0f) -
                        (has(Action::kMoveBack) ? 1.0f : 0.0f);
    const float side = (has(Action::kMoveRight) ? 1.0f : 0.0f) -
                       (has(Action::kMoveLeft) ? 1.0f : 0.0f);
    wish.x = forward.x * ahead + right.x * side;
    wish.z = forward.z * ahead + right.z * side;
    const float length = std::sqrt(wish.x * wish.x + wish.z * wish.z);
    if (length > 0.0f) {
        wish.x /= length;
        wish.z /= length;
    }

    VoxelEngine::PlayerInput input;
    input.wish_direction = wish;
    last_wish_ = wish;
    // The four the sim reads as flags come from the same map, so a rebound key, a pad or a
    // script all arrive here as the action's own bit.
    input.jump_pressed = has(Action::kJump);
    input.sprint_held = has(Action::kSprint);
    input.sneak_held = has(Action::kSneak);
    input.move_forward_held = has(Action::kMoveForward);
    // The sim's sprint-jump boost is written in the engine's yaw convention (forward is
    // (-sin, -cos)); V1's yaw grows toward +X, the mirror of it. Passing the raw V1 angle
    // mirrored the boost's X term, so any heading off the Z axis launched the body sideways.
    input.yaw = -yaw;

    step_with_input(input, delta, camera, resolver, speed_multiplier);
}

void PlayerBody::step_with_input(const VoxelEngine::PlayerInput& input, double delta,
                                 Camera& camera, VoxelEngine::CollisionResolver& resolver,
                                 float speed_multiplier) {
    if (!spawned_) return;
    // A dead body does not walk: the driver gates the input before this call.
    if (dead()) return;
    last_wish_ = input.wish_direction;
    // The jump goes in on the press edge: the sim latches it, so a tap shorter than one 50 ms
    // tick still jumps. Passing the held state alone dropped those taps.
    if (input.jump_pressed && !jump_prev_) sim_.queue_jump();
    jump_prev_ = input.jump_pressed;
    // The fixed 20 Hz tick and however many of them this frame is worth. The sim
    // also reports how far into the next tick the frame sits, which is what makes
    // the eye smooth at a frame rate that is not the tick rate.
    sim_.accumulate_and_tick(delta, input, resolver, VoxelEngine::PlayerSim::STEP_HEIGHT,
                             speed_multiplier);

    // Everything the sim's own ticks hurt the body by: a landing, a drown, suffocation,
    // a cactus. They were queued and never drained, so V1's health never moved.
    const VoxelEngine::DamageEvents damage = sim_.consume_damage_events();
    if (damage.health_delta > 0.0f) {
        const int32_t before = health_;
        health_ = std::max(0, health_ - static_cast<int32_t>(std::lround(damage.health_delta)));
        std::printf("[v1] health: the world took %.1f half-hearts, %d of %d left\n",
                    static_cast<double>(damage.health_delta), health_,
                    farlands::ui::vitals::kMaxHealth);
        if (health_ <= 0 && before > 0) {
            const farlands::Vec3 at = position();
            std::printf("[v1] health: the body died at %.2f,%.2f,%.2f, 0 of %d half-hearts\n",
                        static_cast<double>(at.x), static_cast<double>(at.y),
                        static_cast<double>(at.z), farlands::ui::vitals::kMaxHealth);
        }
        std::fflush(stdout);
    }
    if (damage.hurt) {
        // The lean's bearing: away from an attacker, or one side picked for a hit with no
        // attacker -- a landing or a drown. It is turned into the body's frame here because
        // `hurt_lean_view` works in that frame.
        if (damage.by_attacker) {
            const farlands::Vec3 away =
                VoxelEngine::knockback_direction(position(), damage.attacker_position);
            // Body frame: right = (cos, 0, -sin), back = (sin, 0, cos).
            const float c = std::cos(input.yaw);
            const float s = std::sin(input.yaw);
            hurt_push_local_ = farlands::Vec3{away.x * c - away.z * s, 0.0f,
                                              away.x * s + away.z * c};
        } else {
            hurt_side_ = -hurt_side_;
            hurt_push_local_ = farlands::Vec3{hurt_side_, 0.0f, 0.0f};
        }
    }
    // The hurt window runs on the sim's own ticks, not on the frame's: a frame worth three ticks
    // closes three ticks of it, which is what keeps a 20 Hz rule at 20 Hz whatever the frame rate.
    const uint64_t now = sim_.get_tick_count();
    while (window_tick_ < now) {
        VoxelEngine::mob_hurt::tick(window_);
        ++window_tick_;
    }

    write_eye_camera(delta, camera);
}

void PlayerBody::write_eye_camera(double delta, Camera& camera) {
    // The drawn eye: the interpolated feet plus an eye height eased toward the sim's
    // target (`rendered_eye_height_`), so a crouch lowers the view over a few frames
    // instead of snapping. The horizontal position is the sim's own interpolated camera.
    const float partial = sim_.get_accumulator_fraction();
    const farlands::Vec3 feet = sim_.get_render_position(partial);
    const farlands::Vec3 eye = sim_.get_camera_position(partial);
    const float target = sim_.get_eye_height();
    rendered_eye_height_ +=
        (target - rendered_eye_height_) *
        static_cast<float>(1.0 - std::pow(0.0001, static_cast<double>(delta)));
    camera.x = eye.x;
    camera.y = feet.y + rendered_eye_height_;
    camera.z = eye.z;
    // The body drive owns the drawn camera from here; the front view's flip is re-applied
    // by `apply_third_person` after the aim has read the eye's ray.
    camera.view_flipped = false;
    // The hit's lean, cosmetic and between ticks like the reference path: zero when the
    // window is closed, so writing it every frame is the ordinary case.
    const float fraction = std::clamp(
        sim_.get_render_hurt_anim_ticks(partial) / static_cast<float>(VoxelEngine::kHurtAnimTime),
        0.0f, 1.0f);
    const farlands::Mat3 lean =
        VoxelEngine::hurt_lean_view(farlands::Mat3{}, hurt_push_local_, fraction);
    camera.lean[0] = lean.x.x;
    camera.lean[1] = lean.x.y;
    camera.lean[2] = lean.x.z;
    camera.lean[3] = lean.y.x;
    camera.lean[4] = lean.y.y;
    camera.lean[5] = lean.y.z;
    camera.lean[6] = lean.z.x;
    camera.lean[7] = lean.z.y;
    camera.lean[8] = lean.z.z;
}

void PlayerBody::step_fly(const ActionMap& actions, float yaw, double delta, Camera& camera,
                          const DriveOptions& options) {
    // A dead body does not move, the same gate `step_with_input` holds.
    if (!spawned_ || dead()) return;
    // Fly input: the four directions on the yaw's ground axes (WASD stays cardinal the way
    // walking does) plus world-Y jump/sneak, ONE wish normalised so a diagonal is not faster,
    // times `fly_speed` and the move-speed multiplier -- no sprint term. A screen owns the
    // input, so the wish stays zero while one is up.
    farlands::Vec3 wish{0.0f, 0.0f, 0.0f};
    if (!options.ui_open) {
        const farlands::Vec3 forward = forward_xz(yaw);
        const farlands::Vec3 right = right_xz(yaw);
        const auto has = [&actions](Action action) { return actions.down(action); };
        const float ahead = (has(Action::kMoveForward) ? 1.0f : 0.0f) -
                            (has(Action::kMoveBack) ? 1.0f : 0.0f);
        const float side = (has(Action::kMoveRight) ? 1.0f : 0.0f) -
                           (has(Action::kMoveLeft) ? 1.0f : 0.0f);
        wish.x = forward.x * ahead + right.x * side;
        wish.z = forward.z * ahead + right.z * side;
        if (has(Action::kJump)) wish.y += 1.0f;
        if (has(Action::kSneak)) wish.y -= 1.0f;
    }
    const float length =
        std::sqrt(wish.x * wish.x + wish.y * wish.y + wish.z * wish.z);
    if (length > 0.0f) {
        const float step = camera.fly_speed * options.speed_multiplier *
                           static_cast<float>(delta) / length;
        // The body IS the sim's position, so `reset` carries the flight the way the fly
        // path's own teleport does.
        reset_sim(farlands::Vec3{sim_.get_position().x + wish.x * step,
                                 sim_.get_position().y + wish.y * step,
                                 sim_.get_position().z + wish.z * step});
    } else {
        // Even standing still the fly path resets the sim each frame, which is what keeps
        // the hurt window cleared in flight; V1's mirror goes the same way.
        reset_sim(sim_.get_position());
    }
    rendered_eye_height_ = VoxelEngine::PlayerSim::STANDING_EYE;
    write_eye_camera(delta, camera);
}

} // namespace detail
} // namespace vk1
