// The V1 player body: input in, the game's `PlayerSim` in the middle, an eye out.
//
// See vk_player.hpp for why this is not a second implementation of the movement.

#include "src/client/player/vk_player.hpp"

#include "src/client/player/vk_actions.hpp"

#include "core/block_types.hpp"
#include "engine/collision_resolver.hpp"

#include "src/client/platform/vk_window.hpp"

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
// shorten a walk: looking at the sky does not slow you down in the game either.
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
    // Where a death sends the body back to, which is where it was put. The game records the same
    // thing when its node is ready (`player_controller.cpp:285`).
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
    // themselves, not a column to centre in: the game spawns at exactly (0, y+1, 0), so
    // the body straddles the four columns around the origin the way the node's does.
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
    // No ground yet: the caller asks again next frame. Dropping the body in at
    // `from_y` here instead is what made the first version fall 300 blocks through a
    // world that had not arrived.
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

    // The window first, the way the node decides: the amount it compares is the difficulty-scaled
    // one, and inside the first half only a bigger hit lands, by its excess.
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

    // Through the game's own chain: blocking, armor (this body's points), resistance, protection,
    // absorption. No potion, no shield, which is what a fresh body has.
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
        // What the game does with the inventory on death: nothing. It is kept
        // (`src/godot_bindings/crafting_table_menu.cpp:249` says so), so there is nothing here
        // to clear, drop or hand to another body.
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
    // A dead body does not walk: the node's gate is the death screen, and V1's is this line.
    if (dead()) return;
    last_wish_ = input.wish_direction;
    // The jump goes in on the press edge, like the node's `is_action_just_pressed`
    // (`player_controller_input.cpp`): the sim latches it, so a tap shorter than one 50 ms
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
        // attacker -- the node's own two cases. It is turned into the body's frame here
        // because `hurt_lean_view` works in that frame.
        if (damage.by_attacker) {
            const farlands::Vec3 away =
                VoxelEngine::knockback_direction(position(), damage.attacker_position);
            // Godot's frame: right = (cos, 0, -sin), back = (sin, 0, cos).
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
    // The eye the node draws: the interpolated feet plus an eye height eased toward the
    // sim's target (`rendered_eye_height_`), so a crouch lowers the view over a few frames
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
    // The hit's lean, cosmetic and between ticks like the node's: zero when the window is
    // closed, so writing it every frame is the ordinary case.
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
    // A dead body does not move, the same gate `step_with_input` holds: the node's
    // `_process` returns before the fly block when `dead_` is set.
    if (!spawned_ || dead()) return;
    // `player_controller_input.cpp:57-79`: the four directions on the yaw's ground axes
    // (the node's basis has no pitch, so WASD stays cardinal the way walking does) plus
    // world-Y jump/sneak, ONE wish normalised so a diagonal is not faster, times
    // `fly_speed` and the move-speed multiplier -- no sprint term. A screen owns the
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
        // The node moves `get_global_position()` and then `sim_.reset`s to it: the body
        // IS the sim's position, so the same call carries the flight.
        reset_sim(farlands::Vec3{sim_.get_position().x + wish.x * step,
                                 sim_.get_position().y + wish.y * step,
                                 sim_.get_position().z + wish.z * step});
    } else {
        // Even standing still the node resets the sim each fly frame, which is what
        // keeps the hurt window cleared in flight; V1's mirror goes the same way.
        reset_sim(sim_.get_position());
    }
    rendered_eye_height_ = VoxelEngine::PlayerSim::STANDING_EYE;
    write_eye_camera(delta, camera);
}

void PlayerBody::drive(Window* window, ActionMap& actions, double now, double delta,
                       Camera& camera, const VoxelEngine::ChunkMap& map,
                       VoxelEngine::CollisionResolver& resolver, const DriveOptions& options) {
    // Spawn on the first frame whose ring holds ground under the start column. The
    // column is the game's own (0, 0) -- `player_controller_input.cpp` scans it top-down
    // and drops the feet at exactly (0, y+1, 0) -- not wherever the camera happens to be:
    // a `--cam` override or a pre-spawn drift must not move where the run begins. Before
    // the scan finds ground the body waits, unspawned.
    if (!spawned_) {
        if (!options.world_settled) return;
        if (!spawn_on_ground(map, resolver, 0.0f, 0.0f)) return;
    }
    if (!spawned_reported_) {
        spawned_reported_ = true;
        demo_start_ = now;
        const farlands::Vec3 feet = position();
        run_start_ = feet;
        jump_started_ = false;
        std::printf("[v1] player: PlayerSim spawned on the ground at %.2f,%.2f,%.2f "
                    "(eye %.2f above the feet)\n",
                    static_cast<double>(feet.x), static_cast<double>(feet.y),
                    static_cast<double>(feet.z),
                    static_cast<double>(VoxelEngine::PlayerSim::STANDING_EYE));
        std::fflush(stdout);
        // A run that has to see the bars, or a death, takes its hit here: the same call a hit
        // from a mob will make.
        if (options.start_damage > 0.0f) hurt(options.start_damage);
        if (options.start_air >= 0) sim_.set_air_ticks(options.start_air);
    }

    // Death and the way back. The game waits for the death screen's button; a run with the
    // option set waits its own ticks instead, so a scripted fight can show both.
    if (dead()) {
        if (options.respawn_after_ticks >= 0) {
            ++dead_ticks_;
            if (dead_ticks_ >= options.respawn_after_ticks) {
                dead_ticks_ = 0;
                respawn();
            }
        }
    } else {
        dead_ticks_ = 0;
    }

    if (options.demo) {
        // A scripted walk: forward for five seconds, sprinting for the middle of it, with one
        // jump just before the sprint. The script presses the keys the DEFAULT controls use and
        // lets the action map turn them into movement, rather than filling PlayerInput itself:
        // that is what makes a rebinding change what this run does. With `--bind jump=Enter` the
        // script's Space is bound to nothing, so the body never leaves the ground.
        const double elapsed = now - demo_start_;
        camera.yaw = options.demo_yaw;
        actions.set_virtual_key(Key::kW, elapsed < 5.0);
        actions.set_virtual_key(Key::kLeftShift, elapsed >= 3.2 && elapsed < 5.0);
        // The jump is offered on every frame of its window: a press the tick the body is still
        // falling from the spawn would be swallowed by the sim's own floor check, and the demo
        // would then claim a jump it never made.
        actions.set_virtual_key(Key::kSpace, elapsed >= 3.0 && elapsed < 3.4 && on_floor());
        actions.poll(*window);
        // The jump's number is measured from the feet as the jump was offered, not from
        // the spawn: downhill walking makes the whole run's highest point useless.
        if (actions.down(Action::kJump) && !jump_started_) {
            jump_started_ = true;
            jump_start_y_ = position().y;
            jump_peak_y_ = position().y;
        }
        if (jump_started_ && position().y > jump_peak_y_) jump_peak_y_ = position().y;
        step(actions, camera.yaw, delta, camera, resolver, options.speed_multiplier);
        const uint64_t tick_now = ticks();
        if (tick_now != demo_printed_tick_ && tick_now % 20 == 0) {
            demo_printed_tick_ = tick_now;
            const farlands::Vec3 at = position();
            const farlands::Vec3 speed = velocity();
            std::printf("[v1] demo: tick %llu, at %.2f,%.2f,%.2f, %s, on_floor=%d, "
                        "velocity %.3f,%.3f,%.3f\n",
                        static_cast<unsigned long long>(tick_now), static_cast<double>(at.x),
                        static_cast<double>(at.y), static_cast<double>(at.z), state_name(),
                        on_floor() ? 1 : 0, static_cast<double>(speed.x),
                        static_cast<double>(speed.y), static_cast<double>(speed.z));
            std::fflush(stdout);
        }
        return;
    }

    // The arrow keys' look first, so the wish direction is the yaw this frame ends on; the
    // mouse's look is applied by the frame loop after the body has stepped.
    update_look(window, camera, delta);
    // `fly_mode_` takes the frame the way the node's `_process` does: its own wish and
    // its own sim reset, no walking tick underneath.
    if (fly_mode_) {
        step_fly(actions, camera.yaw, delta, camera, options);
        return;
    }
    if (options.ui_open) {
        // The game's suppressed `PlayerInput`: every field at its default, so the sim ticks
        // with no wish and no held flags while a screen is up.
        step_with_input(VoxelEngine::PlayerInput{}, delta, camera, resolver,
                        options.speed_multiplier);
        return;
    }
    step(actions, camera.yaw, delta, camera, resolver, options.speed_multiplier);
}

void PlayerBody::print_summary() const {
    const farlands::Vec3 at = position();
    if (spawned_reported_) {
        const float walked = std::sqrt((at.x - run_start_.x) * (at.x - run_start_.x) +
                                       (at.z - run_start_.z) * (at.z - run_start_.z));
        std::printf("[v1] player: walked %.2f blocks, jump from y %.2f rising %.2f\n",
                    static_cast<double>(walked), static_cast<double>(jump_start_y_),
                    static_cast<double>(jump_peak_y_ - jump_start_y_));
    }
    const farlands::Vec3 speed = velocity();
    std::printf("[v1] player: %s at %.2f,%.2f,%.2f, on_floor=%d in_water=%d sneaking=%d, "
                "velocity %.3f,%.3f,%.3f, %llu sim ticks\n",
                state_name(), static_cast<double>(at.x), static_cast<double>(at.y),
                static_cast<double>(at.z), on_floor() ? 1 : 0, in_water() ? 1 : 0,
                sneaking() ? 1 : 0, static_cast<double>(speed.x),
                static_cast<double>(speed.y), static_cast<double>(speed.z),
                static_cast<unsigned long long>(ticks()));
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
