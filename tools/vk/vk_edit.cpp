// Aiming and editing, on top of the game's own selection ray and write path.
//
// See vk_edit.hpp for the rule this follows. The short version: this file supplies a
// ray and a "is the player in the way" test, and nothing else.

#include "tools/vk/vk_edit.hpp"

#include "tools/vk/vk_audio.hpp"

#include "core/block_types.hpp"
#include "engine/player_controller.hpp"
#include "tools/vk/vk_player.hpp"
#include "world/block_editor.hpp"

#include <GLFW/glfw3.h>

#include <cmath>
#include <cstring>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

// A press, not a hold: the state the button had last frame decides.
void update_press(GLFWwindow* window, int button, bool& down, bool& pressed) {
    const bool now = glfwGetMouseButton(window, button) == GLFW_PRESS;
    pressed = now && !down;
    down = now;
}

// The game's own placement rule, from `player_controller_place.cpp`: a cell that holds
// the player's body is the one write a placement refuses. It is the box test rather than
// a floor() comparison of the cell, because the body stands half a block off the grid.
[[nodiscard]] bool cell_hits_body(const PlayerBody* body, int32_t bx, int32_t by, int32_t bz) {
    if (body == nullptr || !body->spawned()) {
        return false;
    }
    const farlands::Vec3 feet = body->position();
    const farlands::Vec3 size = VoxelEngine::PlayerSim::STANDING_SIZE;
    const float min_x = static_cast<float>(bx);
    const float min_y = static_cast<float>(by);
    const float min_z = static_cast<float>(bz);
    const bool apart = min_x + 1.0f <= feet.x || min_x >= feet.x + size.x ||
                       min_y + 1.0f <= feet.y || min_y >= feet.y + size.y ||
                       min_z + 1.0f <= feet.z || min_z >= feet.z + size.z;
    return !apart;
}

// The demo's ray: straight ahead first, then further down, until it finds ground. A
// scripted run cannot be aimed by hand, and a horizontal ray over a downhill slope hits
// nothing at all within reach.
[[nodiscard]] AimResult aim_down_until_hit(const VoxelEngine::BlockEditor& editor,
                                           const Camera& camera) {
    static const float kPitches[] = {-35.0f, -55.0f, -75.0f, -89.0f};
    for (const float degrees : kPitches) {
        Camera probe = camera;
        probe.pitch = degrees * kDegreesToRadians;
        const AimResult aim = aim_at_blocks(editor, probe, kReach);
        if (aim.hit) {
            return aim;
        }
    }
    return AimResult{};
}

} // namespace

AimResult aim_at_blocks(const VoxelEngine::BlockEditor& editor, const Camera& camera,
                        double reach) {
    float forward[3] = {0.0f, 0.0f, -1.0f};
    camera_forward(camera, forward);
    // The origin is the camera's position, which is the eye: `PlayerBody` puts the camera
    // on `PlayerSim::get_camera_position`, and the free-fly camera is a camera. That is
    // the eye-origin rule the game's targeting keeps, without a second copy of it.
    const farlands::Vec3 origin{camera.x, camera.y, camera.z};
    const farlands::Vec3 direction{forward[0], forward[1], forward[2]};
    const VoxelEngine::RaycastResult result = editor.raycast_from_ray(origin, direction, reach);
    AimResult aim;
    aim.hit = result.success;
    aim.position = result.position;
    aim.place_position = result.place_position;
    aim.block_id = result.block_id;
    aim.hit_normal = result.hit_normal;
    return aim;
}

EditOutcome break_block(VoxelEngine::BlockEditor& editor, const AimResult& aim) {
    EditOutcome outcome;
    if (!aim.hit) {
        return outcome;
    }
    const int32_t x = static_cast<int32_t>(aim.position.x);
    const int32_t y = static_cast<int32_t>(aim.position.y);
    const int32_t z = static_cast<int32_t>(aim.position.z);
    outcome.before = editor.query_block(x, y, z);
    editor.place_block(x, y, z, VoxelEngine::BlockIDs::AIR);
    outcome.after = editor.query_block(x, y, z);
    outcome.ok = outcome.before != outcome.after;
    return outcome;
}

EditOutcome place_block(VoxelEngine::BlockEditor& editor, const AimResult& aim, int block,
                        const PlayerBody* body) {
    EditOutcome outcome;
    if (!aim.hit || block <= 0) {
        return outcome;
    }
    const int32_t x = static_cast<int32_t>(aim.place_position.x);
    const int32_t y = static_cast<int32_t>(aim.place_position.y);
    const int32_t z = static_cast<int32_t>(aim.place_position.z);
    if (cell_hits_body(body, x, y, z)) {
        return outcome;
    }
    outcome.before = editor.query_block(x, y, z);
    editor.place_block(x, y, z, static_cast<VoxelEngine::BlockID>(block));
    outcome.after = editor.query_block(x, y, z);
    outcome.ok = outcome.before != outcome.after;
    return outcome;
}

void print_edit(const char* what, const AimResult& aim, const EditOutcome& outcome) {
    if (!aim.hit) {
        std::printf("[v1] edit: %s aimed at nothing within %.1f blocks\n", what, kReach);
        std::fflush(stdout);
        return;
    }
    std::printf("[v1] edit: %s at %.0f,%.0f,%.0f (place %.0f,%.0f,%.0f, block %d), "
                "%s, block %d -> %d\n",
                what, static_cast<double>(aim.position.x), static_cast<double>(aim.position.y),
                static_cast<double>(aim.position.z),
                static_cast<double>(aim.place_position.x),
                static_cast<double>(aim.place_position.y),
                static_cast<double>(aim.place_position.z), aim.block_id,
                outcome.ok ? "changed" : "refused", outcome.before, outcome.after);
    // The one line of audio the client needs today: a block going in or out makes its sound. It is
    // played here because this is where an edit reports that it really changed a cell.
    if (outcome.ok) {
        audio().play(std::strcmp(what, "placed") == 0 ? farlands::core::sound::Event::Place
                                                      : farlands::core::sound::Event::Break);
    }
    std::fflush(stdout);
}

AimResult edit_frame(GLFWwindow* window, VoxelEngine::BlockEditor& editor, const Camera& camera,
                     int held_block, const PlayerBody* body, bool demo, double now,
                     EditInput& state) {
    apply_edit_frame(window, editor, camera, held_block, body, demo, now, state);
    return aim_at_blocks(editor, camera, kReach);
}

void apply_edit_frame(GLFWwindow* window, VoxelEngine::BlockEditor& editor, const Camera& camera,
                      int held_block, const PlayerBody* body, bool demo, double now,
                      EditInput& state) {
    if (demo) {
        // Two one-shot windows, half a second apart: wide enough for a frame to land in
        // them at 6 ms a frame, and late enough that the body has walked its script first.
        if (state.demo_start < 0.0) {
            state.demo_start = now;
        }
        const double elapsed = now - state.demo_start;
        if (!state.break_down && elapsed >= 5.5 && elapsed < 5.8) {
            state.break_down = true;
            const AimResult aim = aim_down_until_hit(editor, camera);
            print_edit("broke", aim, break_block(editor, aim));
        } else if (state.break_down && !state.place_down && elapsed >= 6.0 && elapsed < 6.3) {
            state.place_down = true;
            const AimResult aim = aim_down_until_hit(editor, camera);
            print_edit("placed", aim, place_block(editor, aim, held_block, body));
        }
        return;
    }
    bool break_pressed = false;
    bool place_pressed = false;
    update_press(window, GLFW_MOUSE_BUTTON_LEFT, state.break_down, break_pressed);
    update_press(window, GLFW_MOUSE_BUTTON_RIGHT, state.place_down, place_pressed);
    if (!break_pressed && !place_pressed) {
        return;
    }
    const AimResult aim = aim_at_blocks(editor, camera, kReach);
    if (break_pressed) {
        print_edit("broke", aim, break_block(editor, aim));
    }
    if (place_pressed) {
        print_edit("placed", aim, place_block(editor, aim, held_block, body));
    }
}

} // namespace detail
} // namespace vk1
