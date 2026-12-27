// One frame of the hand, the break chips and the third-person body. See the header.

#include "src/client/render/vk_scene_hand.hpp"

#include "core/chunk_map.hpp"
#include "core/inventory.hpp"
#include "core/item_registry.hpp"
#include "core/player_events.hpp"

#include "src/client/mobs/vk_dummy.hpp"
#include "src/client/player/vk_pose_clone.hpp"
#include "core/sound_events.hpp"
#include "render/player_model.hpp"
#include "src/client/platform/vk_audio.hpp"
#include "src/client/makers/vk_block_tools.hpp"
#include "src/client/render/vk_break_chips.hpp"
#include "src/client/render/vk_clouds.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/ui/vk_crosshair_target.hpp"
#include "src/client/render/vk_debug_marks.hpp"
#include "src/client/player/vk_edit.hpp"
#include "src/client/render/vk_environment.hpp"
#include "src/client/render/vk_frame_passes.hpp"
#include "src/client/ui/vk_hud.hpp"
#include "engine/item_drops.hpp"
#include "src/client/ui/vk_launcher.hpp"
#include "src/client/mobs/vk_mobs.hpp"
#include "src/client/platform/vk_options.hpp"
#include "src/client/ui/vk_overlay.hpp"
#include "src/client/player/vk_player.hpp"
#include "src/client/player/vk_player_body.hpp"
#include "src/client/render/vk_pond.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/render/vk_scene_session.hpp"
#include "src/client/render/vk_scene_setup.hpp"
#include "src/client/render/vk_scene_title.hpp"
#include "src/client/render/vk_stream.hpp"
#include "src/client/player/vk_viewmodel.hpp"
#include "src/client/platform/vk_window.hpp"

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

// The breath row's own evidence: the bar has a picture and the health row prints its hits,
// but nothing ever said the air ticks moved. Transitions only -- a drain start, the empty
// mark, the refill -- because the sim ticks breath at 20 Hz and a line a tick is a flood.
void note_air(const PlayerBody* body) {
    static int32_t last = -1;
    if (body == nullptr) {
        last = -1;
        return;
    }
    const int32_t air = body->air_ticks();
    const int32_t max = body->max_air();
    if (air == last) return;
    if (last == max && air < max) {
        std::printf("[v1] air: breath starts draining, %d of %d ticks\n", air, max);
    } else if (air == 0 && last > 0) {
        std::printf("[v1] air: out of breath\n");
    } else if (air == max && last >= 0 && last < max) {
        std::printf("[v1] air: breath refilled\n");
    }
    last = air;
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

void attach_hand(FramePasses& passes, SceneResources& resources, Context&) {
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
    // The look's own delta is the hand's sway, in the units `step_sway` was written for:
    // mouse pixels, the game's `get_relative()`. The camera's turn is the same motion after
    // sensitivity, ~300x smaller, which is what left the hand nearly still.
    const double yaw_delta = state.look_dx;
    const double pitch_delta = state.look_dy;
    const farlands::Vec3 velocity =
        body != nullptr ? body->velocity() : farlands::Vec3{0.0f, 0.0f, 0.0f};
    // The sim's own answer, as the game's hand takes it (`PlayerController::is_on_floor`): a guess
    // from the vertical speed called a jump's apex "grounded" and started the bob in mid-air.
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
    // The mining state's `active` is the game's `break_state.active`: while a block is
    // being broken the hand's swing restarts each time it rests (`tick_swing`).
    viewmodel.set_mining_active(edit.mining.active);
    viewmodel.set_item_draw(edit.item_draw);
    viewmodel.update(inventory, camera, grounded, dt, yaw_delta, pitch_delta);
    // The hurt window's own amount, so the hand shakes while the edge is up. The HUD owns the
    // window; the hand only reads it.
    viewmodel.set_hurt(hud != nullptr ? hud->hurt_amount() : 0.0f);
    // The same window on the body itself: `Hud::set_hurt` is the amount the hurt edge is drawn
    // with, and the third-person body leans by it (`vk_player_body_motion.cpp`). Read from the
    // HUD because that is the one place the window's clock is kept.
    body_view.set_hurt(hud != nullptr ? hud->hurt_amount() : 0.0f);
    // The hand is shaded by the light the eye stands in: the packed word itself, which the
    // viewmodel maps through the mesher's brightness curve the way `get_light_at` does, so a
    // torchlit room lights the block in hand and a cave does not.
    if (world != nullptr) {
        viewmodel.set_eye_light(world->get_light_world(
            static_cast<int32_t>(std::floor(camera.x)),
            static_cast<int32_t>(std::floor(camera.y)),
            static_cast<int32_t>(std::floor(camera.z))));
    }
    // The press edges: one swing per press, as the game's own buttons do. A wand owns
    // its buttons -- its left click confirms the ghost and does not swing.
    if (edit.break_down && !state.prev_break && !edit.wand_held) {
        viewmodel.punch();
        body_view.punch();
        report_event(state, VoxelEngine::PlayerEvent::kPunch);
    }
    // The use signals, not the button: `block_placed` (a block, a pour, a fill, a
    // spawn) and `crafting_table_used` play the weaker place stroke on both hands,
    // `item_swapped` plays the full punch, and a right press that wrote nothing
    // swings nothing.
    if (edit.placed || edit.table_used) {
        viewmodel.place();
        body_view.place();
        report_event(state, VoxelEngine::PlayerEvent::kPlace);
    }
    if (edit.swapped) {
        // A swap is the game's `item_swapped` -> `punch()`; every other use placed or filled,
        // which is `block_placed` -> `place()`.
        viewmodel.punch();
        // `on_item_swapped` also marks the slot instant: the swap lands with no equip.
        viewmodel.note_instant_swap();
        body_view.punch();
    }
    edit.swapped = false;
    edit.placed = false;
    edit.table_used = false;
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
        // The drawn feet sit between the last two 20 Hz tick positions, by the sim's own remainder
        // (`PlayerSim::get_render_position`), which is where the game's node puts the body
        // (`player_controller_input.cpp`). The raw tick position stepped once every 50 ms.
        const farlands::Vec3 feet = body->render_position();
        // The walk's speed is the sim's velocity in blocks a tick times the 20 Hz tick rate: the
        // game's own source (`PlayerModel::walk_speed`, `player_model_pose.cpp`), with no smoothing
        // because the drawn feet are already between ticks and the velocity is per tick, not per
        // frame. The old window over frame-to-frame feet deltas was a workaround for drawing the
        // raw tick position, and it made the legs and the swing lag the body.
        const float speed =
            std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z) * 20.0f;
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
    // L has no capture gate in the game either: the overlay's toggle answers whenever a
    // route is up, screen or no screen.
    if (pose_l_pressed) {
        pose_clone_path_toggle();
    }
    // P with F3 held belongs to the debug screen's report page, so the pose path's gate is
    // the game's own: F3 up and the mouse captured (`pose_clone_debug.cpp:65-70`).
    if (world != nullptr && body != nullptr && pose_p_pressed && pose_captured &&
        !window->key_down(Key::kF3) && !hud.input().virtual_key_down(Key::kF3)) {
        pose_clone_path_plan(*world, body->position());
    }
}

void update_frame_environment(Environment& env, EnvironmentBuffer& buffer, CloudPass& clouds,
                               double dt, const Camera& camera, const PlayerBody* body,
                               bool free_fly, const VoxelEngine::Inventory& inventory,
                               Launcher* launcher, const float view_projection[16]) {
    // The environment for this frame: the eye is the camera, which is the body's eye when
    // the body drives.
    //
    // The player's own glow, resolved the game's way first
    // (`PlayerController::update_held_light`): the default warm light at level 12, and a
    // held item with a "light" entry -- the torch -- claims the level and colour until it
    // is put away. V1 has no toggle row, so the claim is the whole rule and putting the
    // item away restores the default on its own.
    const VoxelEngine::ItemLight* held_light =
        VoxelEngine::ItemRegistry::get_instance().get_item_light(
            inventory.get_selected_block());
    int32_t player_level = VoxelEngine::PlayerLight::DEFAULT_LEVEL;
    farlands::Color player_colour = VoxelEngine::PlayerLight::default_color();
    if (held_light != nullptr && held_light->level > 0) {
        player_level = held_light->level;
        player_colour = farlands::Color{held_light->r, held_light->g, held_light->b, 1.0f};
    }
    env.set_player_light(true, player_level, player_colour);
    // Where the glow hangs is the body's feet -- the controller's position, not the eye's
    // -- and the camera's when there is no body or the fly rig has it.
    env.set_player_position(body != nullptr && !free_fly
                                ? body->render_position()
                                : farlands::Vec3{camera.x, camera.y, camera.z});
    env.update(dt, farlands::Vec3{camera.x, camera.y, camera.z});
    // The matrix the chunk and water shaders project with, in the same upload as the
    // frame's light and fog: one write a frame instead of 64 push-constant bytes a draw.
    env.set_view_projection(view_projection);
    buffer.update(env.frame());
    clouds.update_environment(env.frame());
    // The title's accent bar mixes the same warmth the held items are lit by, on the game's
    // own 0.35 (`TitleScreen::open`), fed while the title is up.
    if (launcher != nullptr && launcher->active()) {
        const auto warmth = env.cycle().get_sun_color_neutral();
        launcher->set_sky_warmth(warmth.r, warmth.g, warmth.b);
    }
}

void streamed_world_tick(StreamedTick& t, AimResult& aim) {
    if (t.hud == nullptr || t.window == nullptr || t.edit_input == nullptr) return;
    // G's edge is tracked every frame, not only while the edit block runs: a press that
    // lands while a screen owns the keyboard must not read as a new one when the screen
    // closes (`ToolLoader::_unhandled_input` sees the press once).
    const bool goblin_down =
        t.window->key_down(Key::kG) || t.hud->input().virtual_key_down(Key::kG);
    const bool goblin_pressed = goblin_down && !t.edit_input->goblin_key_down;
    t.edit_input->goblin_key_down = goblin_down;
    // The drop request is one-shot: it is consumed on this frame whether or not a world is
    // up to catch it, as the loop's own order had it.
    const auto drop = t.hud->take_drop_request();
    // Aiming and editing through the game's own editor: `raycast_from_ray` and
    // `place_block`.
    if (t.world != nullptr && t.options != nullptr && t.options->edit && !t.title_up) {
        // A screen owns the world's input this frame: the game's `_unhandled_input` gate,
        // handed to the edit path as a flag so its own buttons, use and punch all stand down.
        t.edit_input->ui_open = t.hud->screen_open();
        aim = edit_frame(t.hud->input(), t.world->block_editor(), *t.inventory, *t.camera,
                         t.held_block, t.body, t.options->player_demo, t.now, *t.edit_input,
                         t.mobs);
        if (t.edit_input->table_used) t.hud->open_table();  // a press uses a table
        if (t.edit_input->wand_menu_toggle) t.hud->toggle_wand_menu();
        // Putting the wand away puts its menu and its ghost away too (`wand.cpp::_process`):
        // the menu is the tool's, and a plan left behind would look like a pending paste.
        if (t.hud->wand_menu_open() && !t.edit_input->wand_held) {
            t.hud->close_wand_menu();
            wand_tool().cancel();
        }
        // G is the goblin tool's key (`tool_loader.cpp:190-203`): not an F3 combo, gated on
        // the world being driven -- no screen up -- and it drops the body in the cell the
        // crosshair would place a block in, feet on the face's own level
        // (`goblin_spawn.cpp:207-209`).
        if (goblin_pressed && aim.hit && !t.hud->screen_open() && t.mobs != nullptr) {
            const farlands::Vec3 cell = aim.place_position;
            t.mobs->spawn_at("goblin",
                             farlands::Vec3{cell.x + 0.5f, cell.y, cell.z + 0.5f});
        }
    }
    if (aim.hit) vk1::update_crosshair_target(aim.block_id);
    if (t.world == nullptr || t.camera == nullptr || t.inventory == nullptr) {
        return;
    }
    // The game's own update, for this frame, at this camera position.
    t.world->tick(*t.camera, t.dt);
    note_air(t.body);
    if (t.scripts != nullptr) step_world_scripts(*t.scripts, t.frame);
    // The drops, after the world has moved: the game's own resolver and solver, and the
    // map their eased cell light is read from.
    if (t.drops != nullptr) {
        t.drops->set_light_map(&t.world->chunk_map());
        t.drops->step(t.world->collision_resolver(), t.dt);
        // A pile underfoot goes into the pack, from the same reach the game uses -- and the
        // game's reach is measured from the player's FEET (`DroppedItems` reads the node's
        // global position), not the camera: the eye sits 1.62 up, and in third person the
        // camera is metres behind the body, so a camera-space reach collected piles beside
        // the lens and missed the ones at the feet.
        const farlands::Vec3 feet =
            t.body != nullptr
                ? t.body->render_position()
                : farlands::Vec3{t.camera->x, t.camera->y - 1.62f, t.camera->z};
        t.drops->take_near(feet, *t.inventory);
    }
    // A mob on the game's own body and numbers, decided once a 20 Hz tick. The route planner
    // shares the world's worker pool, handed over each frame the way the world hands it to
    // its own users.
    if (t.mobs != nullptr && t.options != nullptr && t.drops != nullptr) {
        t.mobs->set_thread_pool(t.world->thread_pool());
        t.mobs->drive(t.world->chunk_map(), t.world->collision_resolver(),
                      farlands::Vec3{t.camera->x, t.camera->y, t.camera->z},
                      t.options->mob_walk, t.dt, t.world->totals().settled, t.options->mob,
                      t.body, *t.drops);
    }
    // The debug overlays, when the run asked: the chunk lattice and the body boxes. The
    // flags are the HUD's, so F3+B / F3+H toggle them at runtime.
    if (t.overlay != nullptr && t.mobs != nullptr) {
        draw_debug_marks(*t.overlay, *t.camera, *t.mobs, t.hud->debug_marks_borders(),
                         t.hud->debug_marks_hitboxes(), t.paste);
    }
    // The pond, once the fill has settled (src/client/render/vk_pond.hpp).
    if (t.options != nullptr && t.world->totals().settled && t.pond_done != nullptr) {
        pour_once(t.world->block_editor(), t.world->chunk_map(), *t.camera, t.options->pond,
                  t.options->cam_fields > 0, *t.pond_done);
    }
    const VoxelEngine::StreamTotals totals = t.world->totals();
    if (t.bounds != nullptr) {
        t.bounds->columns = t.world->render_distance() * 2 + 1;
        t.bounds->chunks = totals.resident_chunks;
        t.bounds->surfaces = totals.surfaces;
    }
    if (t.boot_phase != nullptr) {
        report_boot_phase(t.hud->launcher(), totals, *t.boot_phase);
    }
    // A dropped stack leaves the eye along the look ray, at a hand's throw -- and the throw
    // PUNCHES: the same full-strength swing a hit makes, not the weaker place stroke
    // (`Hotbar::drop_selected` calls the viewmodel's `punch`).
    if (drop.any) {
        if (t.viewmodel != nullptr) t.viewmodel->punch();
        if (t.body_view != nullptr) t.body_view->punch();
        if (t.drops != nullptr) {
            spawn_drop(*t.drops, drop.block_id, drop.count, *t.camera);
        }
    }
}

} // namespace detail
} // namespace vk1
