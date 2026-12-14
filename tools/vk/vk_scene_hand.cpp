// One frame of the hand, the break chips and the third-person body. See the header.

#include "tools/vk/vk_scene_hand.hpp"

#include "core/chunk_map.hpp"
#include "core/inventory.hpp"
#include "core/light_packing.hpp"
#include "core/player_events.hpp"

#include "tools/vk/vk_dummy.hpp"
#include "tools/vk/vk_pose_clone.hpp"
#include "core/sound_events.hpp"
#include "render/player_model.hpp"
#include "tools/vk/vk_audio.hpp"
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

void attach_hand(FramePasses& passes, SceneResources& resources, Context& context) {
    passes.viewmodel = &resources.viewmodel;
    // The HUD reads the pose adjuster's keys and draws its line, so it needs the same object.
    passes.hud->set_viewmodel(&resources.viewmodel);
    passes.chips = &resources.chips;
    passes.third_person = &resources.third_person;
    passes.skins = &resources.skins;
}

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
    // The look's own delta is the hand's sway: the game feeds it the mouse's delta, and the
    // camera's turn is the same number after the sensitivity is applied.
    const float yaw_delta = camera.yaw - state.last_yaw;
    const float pitch_delta = camera.pitch - state.last_pitch;
    state.last_yaw = camera.yaw;
    state.last_pitch = camera.pitch;
    const farlands::Vec3 velocity =
        body != nullptr ? body->velocity() : farlands::Vec3{0.0f, 0.0f, 0.0f};
    const bool grounded = body != nullptr && !free_fly && std::fabs(velocity.y) < 0.5f;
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
    viewmodel.update(inventory, camera, grounded, dt, yaw_delta, pitch_delta);
    // The hurt window's own amount, so the hand shakes while the edge is up. The HUD owns the
    // window; the hand only reads it.
    viewmodel.set_hurt(hud != nullptr ? hud->hurt_amount() : 0.0f);
    // The same window on the body itself: `Hud::set_hurt` is the amount the hurt edge is drawn
    // with, and the third-person body leans by it (`vk_player_body_motion.cpp`). Read from the
    // HUD because that is the one place the window's clock is kept.
    body_view.set_hurt(hud != nullptr ? hud->hurt_amount() : 0.0f);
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
        // The walk speed, from the ground the feet cover: the sim's `velocity()` is the push the
        // last tick applied and reads zero against a wall or between ticks, while the pose and the
        // footfall both need how fast the body is really walking. The larger of the two, and
        // clamped, so a teleport does not read as a sprint. The feet move on the 20 Hz tick and
        // not on every frame, so one frame's delta is either zero or a spike: the reading is
        // smoothed over a quarter second, longer than a step's half cycle and short enough to
        // stop with the body.
        static farlands::Vec3 last_feet{};
        static bool have_feet = false;
        static double window_distance = 0.0;
        static double window_time = 0.0;
        static float window_speed = 0.0f;
        float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
        if (have_feet && dt > 0.0) {
            const double dx = static_cast<double>(feet.x) - last_feet.x;
            const double dz = static_cast<double>(feet.z) - last_feet.z;
            window_distance += std::sqrt(dx * dx + dz * dz);
            window_time += dt;
            if (window_time >= 0.25) {
                window_speed = static_cast<float>(window_distance / window_time);
                window_distance = 0.0;
                window_time = 0.0;
            }
            speed = std::max(speed, window_speed);
        }
        last_feet = feet;
        have_feet = true;
        // The head takes the aim's elevation too, which is the game's `track_head_look`
        // (`player_model.cpp:275`): the camera's pitch is the aim's, on V1's ray.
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
            const float feet[3] = {camera.x + look.x * 3.0f, camera.y - 1.62f,
                                   camera.z + look.z * 3.0f};
            dummy_spawn(feet, camera.yaw);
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

} // namespace detail
} // namespace vk1
