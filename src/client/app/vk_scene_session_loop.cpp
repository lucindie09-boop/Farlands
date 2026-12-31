// The V1 run's game session: `setup` builds what the old block built, `update`
// and `draw` are the frame's two halves and `run` is the loop. See
// vk_scene_session_loop.hpp.

#include "src/client/app/vk_scene_session_loop.hpp"

#include "core/base_types.hpp"
#include "core/block_types.hpp"
#include "core/chunk_coords.hpp"
#include "src/client/platform/vk_audio.hpp"
#include "src/client/app/vk_capture.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_environment.hpp"
#include "src/client/app/vk_hud.hpp"
#include "src/client/player/vk_look.hpp"
#include "src/client/ui/vk_menu_apply.hpp"
#include "src/client/platform/vk_monitor.hpp"
#include "src/client/base/vk_options.hpp"
#include "src/client/ui/vk_panel_blur.hpp"
#include "src/client/render/vk_render_device.hpp"
#include "src/client/app/vk_scene_report.hpp"
#include "src/client/app/vk_scene_seed.hpp"
#include "src/client/app/vk_scene_setup.hpp"
#include "src/client/app/vk_scene_title.hpp"
#include "src/client/render/vk_stream.hpp"
#include "src/client/base/vk_window.hpp"

#include "ui/boot_phase.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

namespace vk1 {
namespace detail {

namespace {

// `--mob-crowd`'s origin height when the run has no spawned player: the top solid cell
// of the camera's own column, so `spawn_many`'s ground band has ground to find. The
// stream camera starts at y 300 looking down -- its "feet" estimate is a kilometre of
// air otherwise, and the first bench run placed 0 of 500 for exactly that reason.
float crowd_origin_y(const VoxelEngine::ChunkMap& map, float x, float z) {
    const int32_t cx = static_cast<int32_t>(std::floor(x));
    const int32_t cz = static_cast<int32_t>(std::floor(z));
    for (int32_t y = VoxelEngine::WORLD_HEIGHT_Y - 1; y > 0; --y) {
        if (map.get_block_world(cx, y, cz) !=
            static_cast<int>(VoxelEngine::BlockIDs::AIR)) {
            return static_cast<float>(y) + 1.0f;
        }
    }
    return 0.0f;
}

} // namespace

GameSession::GameSession(Window* window, Context* context, SceneResources* resources,
                         const Options* options)
    : window(window), context(context), resources(resources), options(options) {}

GameSession::~GameSession() = default;

int GameSession::setup() {
    // Stone when the flag is not given, which is also what the scripted demo places back.
    held_block = options->held > 0 ? options->held : VoxelEngine::BlockIDs::STONE;
    // V1's own settings and, when asked for, the title over the world: read here because
    // `user://` did not resolve before `install` above.
    run_launcher.begin(*options, resources->passes.hud().launcher());
    resources->passes.hud().launcher().set_boot_phase(farlands::ui::BootPhase::kConfig);
    setup_device();
    setup_world();
    setup_player();
    // Before the first frame: the GPU counters' one-time setup belongs behind the loading
    // screen, not on the first F3 open (`vk_monitor.hpp::warm_gpu`).
    detail::shared_process_monitor().warm_gpu();
    setup_frame();
    return exit_code;
}

void GameSession::setup_device() {
    device = std::make_unique<VulkanRenderDevice>(*context, resources->pipeline,
                                                  resources->textures);
    // Before the streaming world builds meshes: a mesh built before the water id
    // exists would wear the chunk pipeline and draw a lake as stone.
    device->set_water_pipeline(&resources->passes.water());
    device->set_indirect_params(&resources->indirect);  // set 2: params + indirect cmds
    // Before the region is uploaded: the measurement switches and the cull A/B.
    detail::configure_device(*device, *options, &resources->hiz, run_launcher.settings.hiz_occlusion);
    // Before anything uploads: the run is culled or not, same binary (`--nocull` A/B).
    culling = options->cull && run_launcher.settings.frustum_culling;
    if (!culling) device->set_culling_enabled(false);
    if (options->cull_fault) device->set_cull_fault(true);  // the sweep's canary
}

void GameSession::setup_world() {
    // Two run shapes: a fixed neighbourhood built once, or the streamed world
    // and mesh code keeping a ring around the camera.
    stream_rd = options->columns > 0 ? options->columns : 32;
    env = std::make_unique<Environment>(static_cast<float>(stream_rd) *
                                            static_cast<float>(VoxelEngine::CHUNK_WIDTH),
                                        run_launcher.settings.noisy_blocks);
    // The buffer, not a set: the device binds the set for the frame's own slot.
    device->set_environment_buffer(&resources->environment);
    if (options->stream) {
        streamed = std::make_unique<StreamedWorld>();
        std::string why;
        if (!streamed->attach(sim.world, *device, stream_rd, why, options->region_size,
                             options->lod0_distance, options->far2_distance,
                             options->far2_detail)) {
            std::fprintf(stderr, "vulkan_v1: %s\n", why.c_str());
            have_world = false;
            exit_code = 5;
        } else {
            // The save's inventory when the world has one, the seed otherwise: V1 cannot
            // mine yet to fill it, and the digits pick what the editor places.
            if (!streamed->load_inventory(inventory)) detail::Hud::seed(inventory);
            std::printf("[v1] stream: rd %d chunks, %d workers, far region %d lod0>=%d\n",
                        stream_rd, streamed->worker_count(), streamed->far_region_size_xz(),
                        streamed->lod0_region_min_distance());
            std::fflush(stdout);
            // Config and save are behind us; the loop reports the rest from the totals.
            resources->passes.hud().launcher().set_boot_phase(farlands::ui::BootPhase::kSave);
        }
    } else {
        bounds = detail::build_chunks(*device, options->columns);
    }

    if (options->stream) {
        // Above the terrain looking down the flight line; the camera only has to
        // clear the surface band the ring's fog ends inside.
        camera.x = camera.z = 0.0f;
        camera.y = 300.0f;
        camera.pitch = -20.0f * detail::kDegreesToRadians;
    } else {
        camera.x = bounds.centre_x;
        camera.z = bounds.centre_z + 40.0f;
        camera.y = bounds.surface_y + 20.0f;
        camera.pitch = -20.0f * detail::kDegreesToRadians;
    }
    // AFTER the modes, so `--cam` has the last word (vk_camera.cpp).
    detail::apply_cam_override(options->cam, options->cam_fields, camera);
    detail::request_third_person(camera, options->third_person);
}

void GameSession::setup_player() {
    // A pile dropped in front of the eye (`--drop id[,count]`), moved by the drop solver.
    mobs.set_timed_spawn(options->mob_spawn);
    mobs.set_forced_offhand_roll(options->mob_roll);
    // The boot warm (`boot_scene.cpp::warm_goblin`): the mob files' one-time parse --
    // registries on the sim, the goblin's OBJ on the draw -- paid before the first frame.
    if (streamed) { mobs.load(); mob_draw.load(); }
    if (streamed && options->drop_block > 0) {
        drops.spawn(options->drop_block, options->drop_count,
                    farlands::Vec3{camera.x, camera.y + 1.0f, camera.z},
                    farlands::Vec3{0.0f, 0.0f, 0.0f});
        // A second pile a hand's width away: a pair that meets, not two that never touch.
        if (options->drop2_block > 0) {
            drops.spawn(options->drop2_block, options->drop2_count,
                        farlands::Vec3{camera.x + 0.4f, camera.y + 0.9f, camera.z},
                        farlands::Vec3{0.0f, 0.0f, 0.0f});
        }
        if (options->drop_age > 0.0) {
            drops.set_age(options->drop_age);
        }
    }
    // `--fly`'s scripted flight owns the camera, so the two cannot both drive it.
    if (options->player && streamed && !options->fly) {
        body = std::make_unique<PlayerBody>();
    } else if (options->player) {
        std::fprintf(stderr, "vulkan_v1: --player needs --stream and cannot be combined with --fly\n");
    }
    // F hands the camera to the fly rig and back; the body keeps walking from where it stood.
    free_fly = body == nullptr;
    player_drive.demo = options->player_demo;
    player_drive.demo_yaw = options->demo_yaw * detail::kDegreesToRadians;
    player_drive.start_damage = options->player_hurt;
    player_drive.start_air = options->player_air;
    // Wait for the Respawn button by default; `--respawn-after N` auto-respawns for scripted runs.
    player_drive.respawn_after_ticks = options->respawn_after_ticks;

    detail::install_chat(resources->passes.hud(),
                detail::ChatWorld{&camera, body.get(), &mobs, &free_fly,
                          streamed ? &streamed->block_editor() : nullptr, streamed.get(),
                          env.get(), &texture_reload});
    // `--paste <file>`: written once the ring settles so its cells are resident;
    // `--paste-undo` takes it back later in the same run.
    paste = detail::make_paste_script(*options);
    resources->passes.hud().set_debug_screen(options->debug_screen);
}

void GameSession::setup_frame() {
    // A fixed distance per second: 32 blocks/s.
    // The clock starts once the streamed world has settled (or the fixed world's
    // warm-up is done), so `--fly-seconds` and `--frames` measure the same frames.
    flight = std::make_unique<FlightRun>(options->fly, options->fly_seconds, camera.x);

    if (options->clock_pinned) clock.pin(options->clock_seconds);
    clock.start(window->now());
    input_script = InputScript(options->inputs, options->pointers);
    input_script.start(window->now());
    if (clock.pinned()) {
        std::printf("[v1] clock: pinned at %.3f s\n", clock.pinned_seconds());
    }
    // The frame's passes in one bundle: the loop fills it, the cull A/B re-draws it.
    frame_passes.sky = &resources->sky;
    frame_passes.clouds = &resources->passes.clouds();
    frame_passes.device = device.get();
    frame_passes.environment = &resources->environment;
    frame_passes.textures = &resources->textures;
    frame_passes.mobs = &mobs;
    frame_passes.mob_draw = &mob_draw;
    frame_passes.overlay = &resources->overlay;
    frame_passes.hud = &resources->passes.hud();
    frame_passes.drops = &drops; frame_passes.world = streamed ? &streamed->chunk_map() : nullptr;
    frame_passes.inventory = &inventory;
    frame_passes.aim = &aim;
    frame_passes.camera = &camera;
    frame_passes.edit = &edit_input;
    frame_passes.post = &resources->post; frame_passes.heightfield = &resources->heightfield;
    detail::attach_hand(frame_passes, *resources, *context);

    // The first frames are the upload, not frames: skip two before measuring.
    warmup_frames = 2;
    detail::start_audio(options->audio, options->audio_probe, options->audio_play);
    resources->passes.hud().attach_window(window);
    // The debug overlays' starting state: the launch flags, which F3+B and F3+H then
    // toggle at runtime.
    resources->passes.hud().set_debug_marks(options->chunk_borders, options->hitboxes);
    // The screens the run starts with, in the order they must come in (vk_scene_seed.hpp).
    detail::seed_startup_screens(resources->passes.hud(), run_launcher.table, *options, stream_rd);
    // The loop's scripted steps: the paste, the fill demo, the deferred chat script, the
    // bucket's item swap and the texture re-upload, out of this file (vk_scene_hand.hpp).
    scripts = detail::make_frame_scripts(*options, paste, &texture_reload,
                                 streamed ? &streamed->block_editor() : nullptr, camera,
                                 streamed.get(), body.get(), resources->passes.hud(),
                                 inventory, edit_input, resources->textures, *context, *window);
    look_sensitivity = run_launcher.settings.look_sensitivity;
}

void GameSession::run() {
    // `device_lost` is the loop's third exit: begin_frame's false only ever means
    // "skip this frame", so a dead device is the flag, not the return value.
    while (have_world && !window->should_close() && !context->device_lost()) {
        // `--lose-device N`: raise the flag the way a real DEVICE_LOST would, on the
        // Nth presented frame, so the save-and-exit path can be exercised anywhere.
        if (options->lose_device > 0 &&
            static_cast<int32_t>(presented_frames) >= options->lose_device) {
            context->debug_lose_device();
            continue;
        }
        {
            const auto iter_start = std::chrono::steady_clock::now();
            update();
            const auto update_end = std::chrono::steady_clock::now();
            draw();
            const auto iter_end = std::chrono::steady_clock::now();
            update_ms_ = std::chrono::duration<double, std::milli>(update_end - iter_start).count();
            iter_ms_ = std::chrono::duration<double, std::milli>(iter_end - iter_start).count();
        }
        // After the iteration's wall is known, so the entry watch's record pairs
        // this frame's cpu/flush/gpu readings with the iteration they belong to.
        note_entry_frame();
    }
}

void GameSession::update() {
    cpu_start_ = std::chrono::steady_clock::now();
    frame_start_s = window->now();
    // The pump is ~14% of the frame at ~1000 fps; every fourth frame
    // still polls at ~250 Hz, faster than any panel.
    if ((presented_frames & 3u) == 0u) {
        window->poll_events();
    }
    input_script.update(window->now(), *window);
    // A text field owns the keyboard this frame: action edges are suppressed
    // so typing can't fire bound actions (F toggles fly, T re-toggles chat).
    // `down` still tracks, so a key held through the field never edges later.
    auto& actions = resources->passes.hud().input();
    actions.set_edges_suppressed(resources->passes.hud().text_input_active());
    actions.poll(*window);
    now = clock.now(window->now());
    dt = clock.dt(window->now());
    detail::frame_debug(resources->passes.hud(), window, dt);
    // F is the fly toggle: `fly_mode_` on the body (the `--fly` rig is body-less).
    if (body != nullptr && resources->passes.hud().take_fly_toggle()) body->set_fly(!body->fly_mode());
    resources->passes.hud().set_dead(body != nullptr && body->dead());
    detail::maybe_kill_first(mobs, drops, options->mob_kill);
    detail::feed_hurt(resources->passes.hud(), body.get());
    resources->passes.hud().handle_keys(window, inventory, held_block);
    detail::sync_panel_blur(resources->post, detail::blur_screen_open(resources->passes.hud()),
                            window);
    if (body != nullptr) detail::maybe_respawn(*body, resources->passes.hud());
    // What the title's own input asked for: QUIT, PLAY, or the settings screen.
    const bool title_before = run_launcher.title_up;
    run_launcher.title_up = run_launcher.frame(resources->passes.hud().launcher(), *window,
                                                resources->passes.hud().menu());
    cover_fade = detail::advance_title_cover(resources->passes.hud().launcher(), title_before,
                                             run_launcher.title_up, cover_fade, dt);
    detail::step_capture(*window, resources->passes.hud(), body.get(), free_fly,
                         run_launcher.title_up, options->no_mouse_capture);
    if (streamed) {
        // Whatever the menu changed this frame, applied to the knobs that own it.
        const detail::MenuKnobs knobs{device.get(), env.get(), streamed.get(), &look_sensitivity, window,
                              &resources->passes.hud().input(), &run_launcher.settings,
                              &run_launcher.settings_dirty, &run_launcher.table,
                              &run_launcher.table_applied, &resources->passes.clouds(),
                              &resources->overlay, &resources->passes.hud(), &fps_cap,
                              &resources->post, &resources->textures};
        detail::apply_menu_changes(resources->passes.hud().menu(), knobs);
        run_launcher.save_if_dirty(resources->passes.hud().menu());
    }
    if (run_launcher.title_up) {
        // No player over the title: the world drifts behind it instead.
        detail::launcher_orbit(camera, dt);
    } else if (body != nullptr) {
        // Spawn, drive and report are the body's own (vk_player.cpp); the
        // driver hands it the world it collides in and the camera it fills.
        player_drive.world_settled = streamed->totals().settled;
        // A screen owns the input: the `inventory_open_ || table_menu_open_ ||
        // chat_open_ || settings_open_ || wand_menu_open_` gate, which is V1's
        // `screen_open`.
        player_drive.ui_open = resources->passes.hud().screen_open();
        body->drive(window, resources->passes.hud().input(), now, dt, camera,
                    streamed->chunk_map(), streamed->collision_resolver(), player_drive);
    } else {
        detail::update_camera(window, resources->passes.hud().input(), camera, dt,
                              resources->passes.hud().screen_open());
    }
    // Straight along +X, only as far as this frame's own dt allows.
    flight->step(camera, dt, streamed ? streamed->totals().settled : warmup_frames <= 0);
    const Window::LookDelta look_delta =
        detail::apply_mouse_look(*window, camera, look_sensitivity);
    hand_state.look_dx = look_delta.dx; hand_state.look_dy = look_delta.dy;
    // The streamed world's whole frame -- edit and goblin key, the world's tick, the
    // scripts, the drops, the mobs, the debug marks, the pond and the boot rows --
    // lives in vk_scene_hand.cpp.
    detail::StreamedTick tick{&resources->passes.hud(), window, streamed.get(), &inventory,
                              &camera, body.get(), options, held_block, now, dt,
                              presented_frames, &edit_input, &mobs, &resources->overlay,
                              &paste, &drops, &scripts, &bounds, run_launcher.title_up,
                              &boot_phase, &pond_done, &resources->viewmodel,
                              &resources->third_person};
    detail::streamed_world_tick(tick, aim);
    // `--mob-crowd N`: the summon ring once, on the first settled frame -- the same
    // `spawn_many` the chat's `/spawn` calls, at boot instead of at a key press. The
    // name is `--mob`'s when given, the goblin the tools place otherwise.
    if (!mob_crowd_done && streamed != nullptr && options->mob_crowd > 0 &&
        streamed->totals().settled) {
        mob_crowd_done = true;
        const std::string name = options->mob.empty() ? "goblin" : options->mob;
        const farlands::Vec3 feet =
            body != nullptr && body->spawned()
                ? body->position()
                : farlands::Vec3{camera.x,
                                 crowd_origin_y(streamed->chunk_map(), camera.x, camera.z),
                                 camera.z};
        const int32_t placed =
            mobs.spawn_many(options->mob_crowd, name, feet, &streamed->chunk_map());
        std::printf("[v1] mob-crowd: %d of %d %s placed\n", placed, options->mob_crowd,
                    name.c_str());
        std::fflush(stdout);
    }
    // The camera the picture is drawn with: the eye has already done the aiming
    // above, and third person only moves the view back along the same look ray.
    if (resources->passes.hud().take_third_person_toggle()) detail::toggle_camera_view(camera);
    detail::update_hand(resources->viewmodel, resources->chips, resources->third_person,
                        inventory, camera, body.get(), free_fly, dt, edit_input,
                        hand_state, streamed ? &streamed->block_editor() : nullptr,
                        &resources->passes.hud(),
                        streamed ? &streamed->chunk_map() : nullptr, options->pose_clone,
                        options->dummy_ahead);
    // The pose clone's own keys (`pose_clone_debug.cpp:62-77`): K toggles the frozen
    // body, P plans a route from it to the player -- or clears it -- and L flips
    // the overlay. Edges are tracked inside, like the goblin key's.
    detail::update_pose_clone_keys(window, resources->passes.hud(),
                                   streamed ? &streamed->chunk_map() : nullptr,
                                   body.get(), camera, resources->third_person);

    detail::step_frame_scripts(scripts);
}

void GameSession::draw() {
    uint32_t width = 0;
    uint32_t height = 0;
    FrameTarget frame;
    if (!context->begin_frame(frame)) {
        window->framebuffer_size(width, height);
        if (width > 0 && height > 0) {
            context->resize(width, height);
        }
        return;
    }
    device->begin_frame(frame);
    // Jitter and the view-projection first: the environment upload below carries
    // the matrix the chunk and water shaders project with. Jitter moves only the
    // camera's jitter offsets, not the eye the environment reads.
    const float aspect = frame.extent.height > 0
                             ? static_cast<float>(frame.extent.width) /
                                   static_cast<float>(frame.extent.height)
                             : 1.0f;
    detail::apply_camera_jitter(camera, resources->post, static_cast<double>(now));
    detail::view_projection(view_projection, camera, aspect);
    // The environment for this frame: the held item's light claim, the glow at the
    // body's feet, the clock's advance and the two uniform pushes (vk_scene_hand.cpp).
    detail::update_frame_environment(*env, resources->environment, resources->passes.clouds(),
                                     dt, camera, body.get(), free_fly, inventory,
                                     &resources->passes.hud().launcher(), view_projection);
    frame_passes.cmd = frame.cmd;
    frame_passes.extent = frame.extent;
    frame_passes.view_projection = view_projection;
    frame_passes.seconds = static_cast<float>(now);
    frame_passes.sun_direction = env->frame().sun_direction;
    frame_passes.health = body ? body->health() : 20;
    frame_passes.air = body ? body->air_ticks() : 300;
    detail::draw_full_frame(*context, frame_passes, frame, culling);
    if (!context->end_frame()) {
        window->framebuffer_size(width, height);
        if (width > 0 && height > 0) {
            context->resize(width, height);
        }
        return;
    }

    ++presented_frames;
    shot_burst_frame(*context, presented_frames);
    const int32_t drawn = static_cast<int32_t>(device->drawn_surfaces());
    const int32_t entities = mobs.alive_count() + drops.count();
    detail::feed_debug(resources->passes.hud(), camera, context,
                       streamed ? streamed->render_distance() * 2 + 1 : 0, frame.delta_ms,
                       frame.gpu_ms, cpu_ms_, gpu_wait_ms_, entities, streamed.get(),
                       env->cycle().get_time());
    detail::feed_pages(resources->passes.hud(), mobs, camera, frame.delta_ms, frame.gpu_ms,
                       drawn, streamed.get(), now, *env,
                       static_cast<int32_t>(inventory.get_selected_block()),
                       context->last_gpu_passes());

    // Warm-up and the fill are not the flight's worst case. `--measure-delay` then skips
    // a run of settled frames before the stats count, so a benchmark's window is the
    // steady state and not the spawn area's tail.
    const bool settled = streamed ? streamed->totals().settled : warmup_frames <= 0;
    if (!settled) {
        if (!streamed && warmup_frames > 0) --warmup_frames;
    } else if (settled_frames < options->measure_delay) {
        ++settled_frames;
    } else if (frame.delta_ms > 0.0) {
        const uint32_t draws = device->drawn_surfaces();
        const uint32_t vertices = device->drawn_vertices();
        const uint32_t triangles = device->drawn_triangles();
        const uint32_t tested = device->tested_surfaces();
        const uint32_t culled = device->culled_surfaces();
        const uint32_t unbounded = device->unbounded_surfaces();
        second.add(frame.delta_ms, frame.gpu_ms, draws, vertices, triangles, tested,
                   culled, unbounded, context->last_gpu_passes(), device->frame_geometry());
        total.add(frame.delta_ms, frame.gpu_ms, draws, vertices, triangles, tested,
                  culled, unbounded, context->last_gpu_passes(), device->frame_geometry());
    }
    if (second.wall_ms >= 1000.0) {
        detail::print_stats("1s:", second, bounds, false, context);
        second = FrameStats{};
        if (streamed) streamed->print_perf_window();
        if (cpu_window_frames_ > 0) {
            std::printf("[v1] cpu-work 1s: %.2f ms avg over %u frames\n",
                        cpu_window_ms_ / static_cast<double>(cpu_window_frames_),
                        cpu_window_frames_);
            cpu_window_ms_ = 0.0;
            cpu_window_frames_ = 0;
        }
    }
    // The frame's CPU wall so far: update()'s start to here, before the pace
    // sleep, MINUS the time the host spent blocked on the GPU or the present
    // (the slot-fence wait, acquire retries, presenter backpressure --
    // `Context::frame_gpu_wait_ms`). That wait is the GPU's busy time seen from
    // the host: leaving it in made "CPU time" plus "GPU time" read ~1.8x the
    // frame on a GPU-bound run. `frame.delta_ms` is the previous iteration's
    // whole wall, so the readouts still differ by the limiter's share.
    const double cpu_wall_ms = std::chrono::duration<double, std::milli>(
                                   std::chrono::steady_clock::now() - cpu_start_)
                                   .count();
    const double gpu_wait_ms = context->take_frame_gpu_wait_ms();
    cpu_ms_ = std::max(0.0, cpu_wall_ms - gpu_wait_ms);
    gpu_wait_ms_ = gpu_wait_ms;
    cpu_window_ms_ += cpu_ms_;
    ++cpu_window_frames_;
    frame_gpu_ms_ = frame.gpu_ms;
    if (flight->finished ||
        (options->frames > 0 && static_cast<int32_t>(total.frames) >= options->frames)) {
        // A run that ends inside the watch window still gets its record.
        if (entry_watch_ && !entry_printed_) {
            print_entry_frame();
        }
        window->request_close();
    }
    detail::pace_frame(frame_start_s, resources->passes.hud().menu().frame_cap(fps_cap), *window);
}

} // namespace detail
} // namespace vk1
