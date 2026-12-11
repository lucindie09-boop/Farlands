// One frame of the hand, the break chips and the third-person body. See the header.

#include "tools/vk/vk_scene_hand.hpp"

#include "core/chunk_map.hpp"
#include "core/inventory.hpp"
#include "core/light_packing.hpp"
#include "core/player_events.hpp"
#include "tools/vk/vk_break_chips.hpp"
#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_edit.hpp"
#include "tools/vk/vk_frame_passes.hpp"
#include "tools/vk/vk_hud.hpp"
#include "tools/vk/vk_player.hpp"
#include "tools/vk/vk_player_body.hpp"
#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_scene_setup.hpp"
#include "tools/vk/vk_viewmodel.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// One signal, on the bus and in the log: a run's line is what a listener would have done.
void report_event(HandState& state, VoxelEngine::PlayerEvent event) {
    state.events.emit(event);
    std::printf("[v1] event: %s\n", VoxelEngine::PlayerEvents::name(event));
    std::fflush(stdout);
}

} // namespace

void attach_hand(FramePasses& passes, SceneResources& resources, Context& context) {
    passes.viewmodel = &resources.viewmodel;
    passes.chips = &resources.chips;
    passes.third_person = &resources.third_person;
    passes.scene_pass = context.scene_pass();
}

void update_hand(Viewmodel& viewmodel, BreakChips& chips, ThirdPersonBody& body_view,
                 const VoxelEngine::Inventory& inventory, Camera& camera,
                 const PlayerBody* body, bool free_fly, double dt, EditInput& edit,
                 HandState& state,                  const VoxelEngine::BlockEditor* editor, const Hud* hud,
                 const VoxelEngine::ChunkMap* world) {
    if (body != nullptr && !free_fly) {
        apply_third_person(camera, editor);
    }
    static int report_frames = 0;
    if (report_frames < 2) {
        ++report_frames;
        std::printf("[v1] hand: body %d free_fly %d view %d\n", body != nullptr ? 1 : 0,
                    free_fly ? 1 : 0, camera.third_person_view);
        std::fflush(stdout);
    }
    // The look's own delta is the hand's sway: the game feeds it the mouse's delta, and the
    // camera's turn is the same number after the sensitivity is applied.
    const float yaw_delta = camera.yaw - state.last_yaw;
    const float pitch_delta = camera.pitch - state.last_pitch;
    state.last_yaw = camera.yaw;
    state.last_pitch = camera.pitch;
    const farlands::Vec3 velocity =
        body != nullptr ? body->velocity() : farlands::Vec3{0.0f, 0.0f, 0.0f};
    const bool grounded = body != nullptr && !free_fly && std::fabs(velocity.y) < 0.5f;
    viewmodel.update(inventory, camera, grounded, dt, yaw_delta, pitch_delta);
    // The hurt window's own amount, so the hand shakes while the edge is up. The HUD owns the
    // window; the hand only reads it.
    viewmodel.set_hurt(hud != nullptr ? hud->hurt_amount() : 0.0f);
    // The hand is shaded by the light the eye stands in: the same packed word the terrain
    // reads, so a torchlit room lights the block in hand and a cave does not.
    if (world != nullptr) {
        const uint16_t word = world->get_light_world(
            static_cast<int32_t>(std::floor(camera.x)),
            static_cast<int32_t>(std::floor(camera.y)),
            static_cast<int32_t>(std::floor(camera.z)));
        const float level = static_cast<float>(std::max(
            {VoxelEngine::unpack_r(word), VoxelEngine::unpack_g(word),
             VoxelEngine::unpack_b(word), VoxelEngine::unpack_sky(word)}));
        const float lit = std::max(0.2f, level / 15.0f);
        viewmodel.set_eye_light(lit, lit, lit);
    }
    // The press edges: one swing per press, as the game's own buttons do.
    if (edit.break_down && !state.prev_break) {
        viewmodel.punch();
        body_view.punch();
        report_event(state, VoxelEngine::PlayerEvent::kPunch);
    }
    if (edit.place_down && !state.prev_place) {
        viewmodel.place();
        report_event(state, VoxelEngine::PlayerEvent::kPlace);
    }
    state.prev_break = edit.break_down;
    state.prev_place = edit.place_down;
    chips.update(dt);
    if (edit.broke) {
        chips.spawn(edit.broke_id, edit.broke_x, edit.broke_y, edit.broke_z);
        std::printf("[v1] chips: %d at %d,%d,%d, %d in the air\n", 16, edit.broke_x,
                    edit.broke_y, edit.broke_z, chips.count());
        std::fflush(stdout);
        report_event(state, VoxelEngine::PlayerEvent::kBreak);
        edit.broke = false;
    }
    // The body's own signals, from the state it is in now: a hit taken is a health drop, a
    // death is the health reaching zero, a respawn is the counter going up, and a swap is the
    // selected slot changing. Read here because this is the one place both are in hand.
    if (body != nullptr) {
        const int32_t health = body->health();
        if (health < state.last_health && health > 0) {
            report_event(state, VoxelEngine::PlayerEvent::kDamaged);
        }
        if (body->dead() && !state.last_dead) {
            report_event(state, VoxelEngine::PlayerEvent::kDied);
        }
        if (body->respawns() > state.last_respawns) {
            report_event(state, VoxelEngine::PlayerEvent::kRespawned);
        }
        state.last_health = health;
        state.last_dead = body->dead();
        state.last_respawns = body->respawns();
    }
    const int32_t slot = inventory.get_selected_slot();
    if (state.last_slot >= 0 && slot != state.last_slot) {
        report_event(state, VoxelEngine::PlayerEvent::kSwap);
    }
    state.last_slot = slot;
    if (body != nullptr && !free_fly) {
        const farlands::Vec3 feet = body->position();
        const float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
        body_view.update(dt, feet.x, feet.y, feet.z, camera.yaw, speed, grounded);
        body_view.set_visible(camera.third_person_view != 0);
        body_view.set_held(static_cast<int32_t>(inventory.get_selected_block()));
        if (body_view.visible() && !state.body_reported) {
            state.body_reported = true;
            std::printf("[v1] body: box rig, walk %.2f, phase %.2f, punch %.2f, held %d, at "
                        "%.2f,%.2f,%.2f\n",
                        body_view.swing(), body_view.phase(), body_view.punch_amount(),
                        body_view.held(), static_cast<double>(feet.x),
                        static_cast<double>(feet.y), static_cast<double>(feet.z));
            std::fflush(stdout);
        }
    }
}

} // namespace detail
} // namespace vk1
