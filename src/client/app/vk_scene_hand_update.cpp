// The hand's per-frame step and the pose clone's keys, split from `vk_scene_hand.cpp`:
// the camera's third-person pull, the viewmodel's clocks and strokes, the body's pose,
// the footfalls and the K/P/L edges.

#include "src/client/app/vk_scene_hand.hpp"

#include "core/chunk_map.hpp"
#include "core/inventory.hpp"
#include "core/sound_events.hpp"

#include "render/player_model.hpp"
#include "src/client/mobs/vk_dummy.hpp"
#include "src/client/player/vk_pose_clone.hpp"
#include "src/client/platform/vk_audio.hpp"
#include "src/client/app/vk_break_chips.hpp"
#include "src/client/app/vk_hud.hpp"
#include "src/client/player/vk_edit.hpp"
#include "src/client/player/vk_player.hpp"
#include "src/client/player/vk_player_body.hpp"
#include "src/client/player/vk_viewmodel.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/base/vk_window.hpp"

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

// The footfall's own clock, one per process. The walk's pose phase passes a leg's plant twice a
// cycle (`src/render/walk_swing.hpp`: one cycle is 0.4716 s at full swing), and the step sound
// lands on those two points. `half` is which half of the cycle the pose clock was in last frame,
// -1 before the first frame; `steps` is what the run's line counts.
struct FootfallClock {
    int32_t half = -1;
    int32_t steps = 0;
};

// The look direction from the camera's yaw and pitch, the same basis `vk_camera.cpp` builds
// (`yaw 0` looks down -Z). The listener is the eye, so the ears turn with the view.
farlands::Vec3 look_direction(const Camera& camera) {
    const float cp = std::cos(camera.pitch);
    return farlands::Vec3{std::sin(camera.yaw) * cp, std::sin(camera.pitch),
                          -std::cos(camera.yaw) * cp};
}

} // namespace

void update_hand(Viewmodel& viewmodel, BreakChips& chips, ThirdPersonBody& body_view,
                 const VoxelEngine::Inventory& inventory, Camera& camera,
                 const PlayerBody* body, bool free_fly, double dt, EditInput& edit,
                 HandState& state,                  const VoxelEngine::BlockEditor* editor, const Hud* hud,
                 const VoxelEngine::ChunkMap* world, bool pose_clone_lock, bool dummy_ahead) {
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
    // The look's own delta is the hand's sway, in the units `step_sway` was written for:
    // mouse pixels. The camera's turn is the same motion after sensitivity, ~300x
    // smaller, which is what left the hand nearly still.
    const double yaw_delta = state.look_dx;
    const double pitch_delta = state.look_dy;
    const farlands::Vec3 velocity =
        body != nullptr ? body->velocity() : farlands::Vec3{0.0f, 0.0f, 0.0f};
    // The sim's own answer (`PlayerSim::on_floor`): a guess from the vertical speed
    // called a jump's apex "grounded" and started the bob in mid-air.
    const bool grounded = body != nullptr && !free_fly && body->on_floor();
    // The ears are at the eye and turn with the look, before anything this frame is played.
    // Setting them costs four numbers while the device is closed, which is every run without
    // `--audio`.
    audio().set_listener(farlands::Vec3{camera.x, camera.y, camera.z}, look_direction(camera));
    // The arm wears the player's skin: the hand is given the same atlas the third-person body
    // loaded, on the first frame, and from then on draws its sleeve per pixel
    // (`Viewmodel::set_skin`), so `--skin` moves both arms.
    static bool arm_skin_sent = false;
    if (!arm_skin_sent) {
        arm_skin_sent = true;
        viewmodel.set_skin(body_view.skin_image());
    }
    // While a block is being broken the hand's swing restarts each time the clock rests
    // (`tick_swing`), so the crack and the stroke stay in step.
    viewmodel.set_mining_active(edit.mining.active);
    viewmodel.set_item_draw(edit.item_draw);
    viewmodel.update(inventory, camera, grounded, dt, yaw_delta, pitch_delta);
    // The hurt window's own amount, so the hand shakes while the edge is up. The HUD owns the
    // window; the hand only reads it.
    viewmodel.set_hurt(hud != nullptr ? hud->hurt_amount() : 0.0f);
    // The same window on the body itself: `Hud::hurt_amount` is the amount the hurt edge is
    // drawn with, and the third-person body leans by it (`vk_player_body_motion.cpp`). Read
    // from the HUD because that is the one place the window's clock is kept.
    body_view.set_hurt(hud != nullptr ? hud->hurt_amount() : 0.0f);
    // The model's own red flash, from the body's hurt clocks rather than the HUD's
    // amount: the low-health beat holds the HUD's number up, and it is not a hit.
    body_view.set_hurt_flash(body != nullptr ? body->hurt_flash_fraction() : 0.0f);
    // The hand is shaded by the light the eye stands in: the packed word itself, which the
    // viewmodel maps through the mesher's brightness curve the way `get_light_at` does, so a
    // torchlit room lights the block in hand and a cave does not.
    if (world != nullptr) {
        viewmodel.set_eye_light(world->get_light_world(
            static_cast<int32_t>(std::floor(camera.x)),
            static_cast<int32_t>(std::floor(camera.y)),
            static_cast<int32_t>(std::floor(camera.z))));
    }
    // The press edges: one swing per press. A wand owns its buttons -- its left click
    // confirms the ghost and does not swing.
    if (edit.break_down && !state.prev_break && !edit.wand_held) {
        viewmodel.punch();
        body_view.punch();
        report_event(state, VoxelEngine::PlayerEvent::kPunch);
    }
    // The use signals, not the button: a placed block or an opened table plays the weaker
    // place stroke on both hands, a swap plays the full punch, and a right press that
    // wrote nothing swings nothing.
    if (edit.placed || edit.table_used || edit.campfire_used) {
        viewmodel.place();
        body_view.place();
        report_event(state, VoxelEngine::PlayerEvent::kPlace);
    }
    if (edit.swapped) {
        // A swap is a full punch; every other use placed or filled, the weaker stroke.
        viewmodel.punch();
        // A swap also marks the slot instant: the swap lands with no equip.
        viewmodel.note_instant_swap();
        body_view.punch();
    }
    edit.swapped = false;
    edit.placed = false;
    edit.table_used = false;
    edit.campfire_used = false;
    state.prev_break = edit.break_down;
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
        // The drawn feet sit between the last two 20 Hz tick positions, by the sim's own
        // remainder (`PlayerSim::get_render_position`). The raw tick position stepped once
        // every 50 ms.
        const farlands::Vec3 feet = body->render_position();
        // The walk's speed is the sim's velocity in blocks a tick times the 20 Hz tick rate,
        // with no smoothing because the drawn feet are already between ticks and the velocity
        // is per tick, not per frame.
        const float speed =
            std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z) * 20.0f;
        // The head takes the aim's elevation too: the camera's pitch is the aim's, on this ray.
        body_view.update(dt, feet.x, feet.y, feet.z, camera.yaw, camera.pitch, speed, grounded,
                         body->move_direction());
        // `--dummy`: one body put down where the eye is looking, once, so a shot has something to
        // punch and the edit path's aim has something to meet. Its feet are the eye's own floor:
        // the camera stands 1.62 above them, the same number the body's eye height is.
        if (dummy_ahead) {
            static bool dummy_done = false;
            if (!dummy_done) {
                dummy_done = true;
                const farlands::Vec3 look = look_direction(camera);
                const float dummy_feet[3] = {camera.x + look.x * 3.0f, camera.y - 1.62f,
                                             camera.z + look.z * 3.0f};
                dummy_spawn(dummy_feet, camera.yaw);
            }
        }
        // `--pose-clone`: the K key's own entry, taken once the pose has been stepped for this
        // frame, so a still shot freezes the pose a person was looking at. One clone a run, and
        // the latch is here rather than in the loop so the shot's second draw cannot add another.
        if (pose_clone_lock) {
            static bool pose_clone_done = false;
            if (!pose_clone_done) {
                pose_clone_done = true;
                pose_clone_toggle(body_view, feet, camera.yaw, camera.pitch);
            }
        }
        // The footfall: a step on each leg's plant, which is the pose clock's half-cycle. A body
        // standing still never leaves half 0, so it makes no sound, and a body in the air keeps
        // the phase it left the ground with -- `grounded` is the gate. The sound comes from the
        // feet, not from the ears, so it is the positional path and not the flat one.
        static FootfallClock footfall;
        if (grounded && body_view.swing() > 0.05) {
            const int32_t half = static_cast<int32_t>(body_view.phase() * 2.0);
            if (footfall.half >= 0 && half != footfall.half) {
                ++footfall.steps;
                audio().play_at(farlands::core::sound::Event::Step,
                                farlands::Vec3{feet.x, feet.y, feet.z});
                if (footfall.steps == 1 || footfall.steps % 8 == 0) {
                    std::printf("[v1] audio: %d steps, %lld sounds played, clop at %.2f of "
                                "full\n",
                                footfall.steps, static_cast<long long>(audio().played()),
                                static_cast<double>(farlands::core::sound::sound_for(
                                                        farlands::core::sound::Event::Step)
                                                        .volume));
                    std::fflush(stdout);
                }
            }
            footfall.half = half;
        }
        body_view.set_visible(camera.third_person_view != 0);
        body_view.set_held(static_cast<int32_t>(inventory.get_selected_block()));
        if (body_view.visible() && !state.body_reported) {
            state.body_reported = true;
            std::printf("[v1] body: player.glb's %d parts, walk %.2f, phase %.2f, punch "
                        "%.2f, held %d, at %.2f,%.2f,%.2f\n",
                        VoxelEngine::player_model::kPartCount,
                        body_view.swing(), body_view.phase(), body_view.punch_amount(),
                        body_view.held(), static_cast<double>(feet.x),
                        static_cast<double>(feet.y), static_cast<double>(feet.z));
            std::fflush(stdout);
        }
    }
}

void update_pose_clone_keys(Window* window, Hud& hud, const VoxelEngine::ChunkMap* world,
                            const PlayerBody* body, Camera& camera,
                            ThirdPersonBody& clone_body) {
    if (window == nullptr) return;
    // The keys' edges are tracked every frame, like the goblin key's: a press that lands
    // while a screen owns the keyboard must not read as a new one when the screen closes.
    const auto pose_key = [window, &hud](Key key, bool& prev) {
        const bool down_key = window->key_down(key) || hud.input().virtual_key_down(key);
        const bool pressed = down_key && !prev;
        prev = down_key;
        return pressed;
    };
    static bool pose_k_down = false;
    static bool pose_p_down = false;
    static bool pose_l_down = false;
    const bool pose_k_pressed = pose_key(Key::kK, pose_k_down);
    const bool pose_p_pressed = pose_key(Key::kP, pose_p_down);
    const bool pose_l_pressed = pose_key(Key::kL, pose_l_down);
    const bool pose_captured = window->cursor_captured();
    if (pose_k_pressed && pose_captured && !hud.screen_open()) {
        const farlands::Vec3 feet =
            body != nullptr ? body->render_position()
                            : farlands::Vec3{camera.x, camera.y - 1.62f, camera.z};
        pose_clone_toggle(clone_body, feet, camera.yaw, camera.pitch);
    }
    // L has no capture gate either: the overlay's toggle answers whenever a route is up,
    // screen or no screen.
    if (pose_l_pressed) {
        pose_clone_path_toggle();
    }
    // P with F3 held belongs to the debug screen's report page, so the pose path's gate is:
    // F3 up, the mouse captured, and no screen owning the keyboard -- typing 'p' in the
    // chat must not plan a route (P is a raw key, not an action, so the edge
    // suppression does not reach it).
    if (world != nullptr && body != nullptr && pose_p_pressed && pose_captured &&
        !hud.screen_open() &&
        !window->key_down(Key::kF3) && !hud.input().virtual_key_down(Key::kF3)) {
        pose_clone_path_plan(*world, body->position());
    }
}

} // namespace detail
} // namespace vk1
