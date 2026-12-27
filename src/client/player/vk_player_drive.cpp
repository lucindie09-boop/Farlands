// The player body's frame driver and run summary, split from `vk_player.cpp` at the
// line cap: spawn gating, the scripted walk, death/respawn timing and the final line.

#include "src/client/player/vk_player.hpp"

#include "src/client/base/vk_actions.hpp"
#include "src/client/base/vk_window.hpp"

#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

void PlayerBody::drive(Window* window, ActionMap& actions, double now, double delta,
                       Camera& camera, const VoxelEngine::ChunkMap& map,
                       VoxelEngine::CollisionResolver& resolver, const DriveOptions& options) {
    // Spawn on the first frame whose ring holds ground under the start column. The column
    // is (0, 0): the scan runs top-down and drops the feet at exactly (0, y+1, 0), not
    // wherever the camera happens to be, so a `--cam` override or a pre-spawn drift must
    // not move where the run begins. Before the scan finds ground the body waits,
    // unspawned.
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

    // Death and the way back. A run with no death screen waits its own ticks instead, so a
    // scripted fight can show both.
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
    // `fly_mode_` takes the frame on its own path: its own wish and its own sim reset, no
    // walking tick underneath.
    if (fly_mode_) {
        step_fly(actions, camera.yaw, delta, camera, options);
        return;
    }
    if (options.ui_open) {
        // The suppressed PlayerInput: every field at its default, so the sim ticks with no
        // wish and no held flags while a screen is up.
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
