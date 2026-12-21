// The V1 driver: the camera, the input and the frame loop.

#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_scene_report.hpp"
#include "tools/vk/vk_scene_stats.hpp"

#include "core/block_types.hpp"
#include "core/chunk_coords.hpp"
#include "core/item_registry.hpp"
#include "core/shard_lock.hpp"
#include "tools/vk/vk_capture.hpp"
#include "tools/vk/vk_clock.hpp"
#include "tools/vk/vk_frame_passes.hpp"
#include "tools/vk/vk_menu_apply.hpp"
#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_edit.hpp"
#include "tools/vk/vk_far_hole_camera.hpp"
#include "tools/vk/vk_launcher.hpp"
#include "tools/vk/vk_actions.hpp"
#include "tools/vk/vk_audio.hpp"
#include "tools/vk/vk_input_script.hpp"
#include "tools/vk/vk_items.hpp"
#include "tools/vk/vk_liquid.hpp"
#include "tools/vk/vk_look.hpp"
#include "tools/vk/vk_environment.hpp"
#include "tools/vk/vk_options.hpp"
#include "tools/vk/vk_overlay.hpp"
#include "tools/vk/vk_paste.hpp"
#include "tools/vk/vk_pipeline.hpp"
#include "tools/vk/vk_player.hpp"
#include "tools/vk/vk_pose_clone.hpp"
#include "tools/vk/vk_render_device.hpp"
#include "tools/vk/vk_sky.hpp"
#include "tools/vk/vk_platform.hpp"
#include "tools/vk/vk_mobs.hpp"
#include "tools/vk/vk_pond.hpp"
#include "tools/vk/vk_scene_hand.hpp"
#include "tools/vk/vk_scene_passes.hpp"
#include "tools/vk/vk_scene_setup.hpp"
#include "tools/vk/vk_crosshair_target.hpp"
#include "tools/vk/vk_debug_marks.hpp"
#include "tools/vk/vk_nav_trace.hpp"
#include "tools/vk/vk_scene_seed.hpp"
#include "tools/vk/vk_scene_session.hpp"
#include "tools/vk/vk_scene_title.hpp"
#include "tools/vk/vk_texture_sources.hpp"
#include "tools/vk/vk_water.hpp"

#include "ui/boot_phase.hpp"
#include "tools/vk/vk_stream.hpp"

#include "tools/vk/vk_window.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

namespace vk1 {

namespace {

using detail::Options;
using detail::parse_options;
// The report lines and the settings join live beside this file: the frame loop prints
// nothing itself and touches no knob itself.
using detail::apply_menu_changes;
using detail::MenuKnobs;
using detail::present_mode_name;
using detail::print_stats;

// The context is the resize callback's user pointer: no global, no window state.
void on_framebuffer_resized(void* user, uint32_t width, uint32_t height) {
    auto* context = static_cast<Context*>(user);
    if (context != nullptr && width > 0 && height > 0) {
        context->resize(width, height);
    }
}

} // namespace

int run(Window* window, int argc, char** argv) {
    const Options options = parse_options(argc, argv);
    const char* shader_dir = options.shader_dir;
    // Before the texture array is built: a pack's faces win over the shipped ones.
    if (!options.texture_pack.empty()) {
        set_texture_pack(options.texture_pack, options.user_dir + "/packs");
    }
    // The two biome answers: no window, no world, one generator and two prints.
    if (options.biome_fields == 2 || !options.nearest_biome.empty()) return detail::run_biome_probe(options);
    if (options.far_hole_demo) return detail::run_far_hole_demo();
    uint32_t width = 0;
    uint32_t height = 0;
    window->framebuffer_size(width, height);

    Context context;
    // Before create(): the present mode, the validation layer and the pipeline cache path.
    detail::configure_context(context, options);
    if (!context.create(window, width, height)) {
        std::fprintf(stderr, "vulkan_v1: no usable Vulkan device or swapchain\n");
        context.destroy();
        return 2;
    }
    // `--shot` needs each frame copied before present, while the swapchain image is still ours.
    context.set_frame_capture(options.shot != nullptr || options.shot_alt != nullptr ||
                              options.shot_control != nullptr || shot_burst_enabled());
    window->set_resize_callback(on_framebuffer_resized, &context);
    // The mode actually created, not the one asked for: a surface without mailbox stays on fifo.
    std::printf("[v1] device %s; cpu %s; present %s, gpu timestamps %s\n",
                context.device_description().c_str(), detail::cpu_description().c_str(),
                present_mode_name(context.present_mode()), context.has_gpu_timestamps() ? "on" : "off");
    std::fflush(stdout);

    detail::SceneResources resources;
    const int setup_code = resources.create(context, shader_dir);
    if (setup_code != 0) return setup_code;
    resources.post.set_effects(options.effects);
    detail::start_body_skin(resources, options);
    TextureArray& textures = resources.textures;
    EnvironmentBuffer& environment = resources.environment;
    ChunkPipeline& pipeline = resources.pipeline;
    detail::ScenePasses& passes = resources.passes;
    Overlay& overlay = resources.overlay;
    SkyPass& sky = resources.sky;
    if (options.edit && !options.stream) {
        std::fprintf(stderr, "vulkan_v1: --edit needs --stream: the editor writes into the map\n");
    }
    // Stone when the flag is not given, which is also what the scripted demo places back.
    int held_block = options.held > 0 ? options.held : VoxelEngine::BlockIDs::STONE;
    // The save's inventory when the world has one, the seed otherwise: V1 cannot mine yet to
    // fill it, and the digits pick what the editor places.
    VoxelEngine::Inventory inventory;
    // `user://` means this directory (tools/vk/vk_platform.hpp); the save lives under it.
    detail::install(options.user_dir);
    // V1's own settings and, when asked for, the title over the world: read here because
    // `user://` did not resolve before `install` above.
    detail::RunLauncher run_launcher;
    run_launcher.begin(options, passes.hud().launcher());
    passes.hud().launcher().set_boot_phase(farlands::ui::BootPhase::kConfig);

    int code = 0;
    uint64_t integrity_drops = 0;
    {
        // The device is scoped: it holds pipelines and buffers owned by the
        // objects above it, so it has to die before them, not at the end of run().
        VulkanRenderDevice device(context, pipeline, textures);
        // Before the streaming world builds its meshes: the updater's material source
        // reads the water's id from the device, and a mesh built before it existed would
        // wear the chunk pipeline and draw a lake as if it were stone.
        device.set_water_pipeline(&passes.water());
        device.set_indirect_params(&resources.indirect);  // set 2: params + indirect cmds
        // Before the region is uploaded: the measurement switches and the cull A/B.
        detail::configure_device(device, options, &resources.hiz);
        // Before anything uploads: the run is culled or not, same binary (`--nocull` A/B).
        const bool culling = options.cull && run_launcher.settings.frustum_culling;
        if (!culling) device.set_culling_enabled(false);
        if (options.cull_fault) device.set_cull_fault(true);  // the sweep's canary
        // Two shapes of run: a fixed neighbourhood built once, or the game's own world and
        // mesh code keeping a ring around the camera.
        std::unique_ptr<detail::StreamedWorld> streamed;
        detail::SceneBounds bounds;
        bool have_world = true;
        // Not const: the menu's render distance moves it. 32 is the game's own Render Distance
        // default, and more than the LOD distance (6), so the ladder has room to reduce.
        int32_t stream_rd = options.columns > 0 ? options.columns : 32;
        // Its position is set once the world shape is known.
        detail::Camera camera;
        // The hour and the fog, from the world's own radius (the fog ends inside the ring).
        detail::Environment env(static_cast<float>(stream_rd) *
                                    static_cast<float>(VoxelEngine::CHUNK_WIDTH),
                                run_launcher.settings.noisy_blocks);
        // The buffer, not a set: the device binds the set for the frame's own slot.
        device.set_environment_buffer(&environment);
        if (options.stream) {
            streamed = std::make_unique<detail::StreamedWorld>();
            std::string why;
            if (!streamed->start(device, stream_rd, why, options.region_size, options.lod0_distance,
                                 options.far2_distance, options.far2_detail)) {
                std::fprintf(stderr, "vulkan_v1: %s\n", why.c_str());
                have_world = false;
                code = 5;
            } else {
                if (!streamed->load_inventory(inventory)) detail::Hud::seed(inventory);
                std::printf("[v1] stream: rd %d chunks, %d workers, far region %d lod0>=%d\n",
                            stream_rd, streamed->worker_count(), streamed->far_region_size_xz(),
                            streamed->lod0_region_min_distance());
                std::fflush(stdout);
                // Config and save are behind us; the loop reports the rest from the totals.
                passes.hud().launcher().set_boot_phase(farlands::ui::BootPhase::kSave);
            }
        } else {
            bounds = detail::build_chunks(device, options.columns);
        }

        if (options.stream) {
            // Above the terrain and looking down the flight line: the ring comes from the
            // terrain's own surface band, so the camera only has to be clear of the ground.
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
        detail::apply_cam_override(options.cam, options.cam_fields, camera);
        detail::request_third_person(camera, options.third_person);
        // A pile dropped in front of the eye (`--drop id[,count]`), moved by the game's solver.
        detail::ItemDrops drops;
        detail::Mobs mobs;
        mobs.set_timed_spawn(options.mob_spawn);
        mobs.set_forced_offhand_roll(options.mob_roll);
        // The game's boot warm (`boot_scene.cpp::warm_goblin`): the mob files' one-time parse --
        // the registries and the goblin's OBJ -- is paid before the first frame rather than on
        // the first spawn's tick, while the title is still up.
        if (streamed) mobs.load();
        if (streamed && options.drop_block > 0) {
            drops.spawn(options.drop_block, options.drop_count,
                        farlands::Vec3{camera.x, camera.y + 1.0f, camera.z},
                        farlands::Vec3{0.0f, 0.0f, 0.0f});
            // A second pile a hand's width away, so the merge is a pair that meets on the
            // ground rather than two that never touch.
            if (options.drop2_block > 0) {
                drops.spawn(options.drop2_block, options.drop2_count,
                            farlands::Vec3{camera.x + 0.4f, camera.y + 0.9f, camera.z},
                            farlands::Vec3{0.0f, 0.0f, 0.0f});
            }
            if (options.drop_age > 0.0) {
                drops.set_age(options.drop_age);
            }
        }
        // `--fly`'s scripted flight owns the camera, so the two cannot both drive it.
        std::unique_ptr<detail::PlayerBody> body;
        if (options.player && streamed && !options.fly) {
            body = std::make_unique<detail::PlayerBody>();
        } else if (options.player) {
            std::fprintf(stderr, "vulkan_v1: --player needs --stream and cannot be combined with --fly\n");
        }
        // F hands the camera to the fly rig and back; the body keeps walking from where it stood.
        bool free_fly = body == nullptr;
        detail::PlayerBody::DriveOptions player_drive;
        player_drive.demo = options.player_demo;
        player_drive.demo_yaw = options.demo_yaw * detail::kDegreesToRadians;
        player_drive.start_damage = options.player_hurt;
        player_drive.start_air = options.player_air;
        // Wait for the Respawn button by default; `--respawn-after N` auto-respawns for scripted runs.
        player_drive.respawn_after_ticks = options.respawn_after_ticks;
                detail::AimResult aim;
        detail::EditInput edit_input;

        bool texture_reload = false;
        detail::install_chat(passes.hud(), {&camera, body.get(), &mobs, &free_fly,
                                             streamed ? &streamed->block_editor() : nullptr,
                                             streamed.get(), &env, &texture_reload});
        // `--paste <file>`: planned and written once the ring has settled, so the cells it
        // touches are resident; `--paste-undo` takes it back later in the same run.
        detail::PasteScript paste = detail::make_paste_script(options);
        passes.hud().set_debug_screen(options.debug_screen);

        // A fixed distance per second: 32 blocks/s, the same probes/probe_fly.gd flies at.
        // The clock starts once the streamed world has settled (or the fixed world's
        // warm-up is done), so `--fly-seconds` and `--frames` measure the same frames.
        detail::FlightRun flight(options.fly, options.fly_seconds, camera.x);

        FrameTarget frame;
        detail::RunClock clock;
        if (options.clock_pinned) clock.pin(options.clock_seconds);
        clock.start(window->now());
        detail::InputScript input_script(options.inputs, options.pointers);
        input_script.start(window->now());
        if (clock.pinned()) {
            std::printf("[v1] clock: pinned at %.3f s\n", clock.pinned_seconds());
        }
        // The frame's passes in one bundle: the loop fills it, the cull A/B re-draws it.
        detail::FramePasses frame_passes;
        frame_passes.sky = &sky;
        frame_passes.clouds = &passes.clouds();
        frame_passes.device = &device;
        frame_passes.environment = &environment;
        frame_passes.textures = &textures;
        frame_passes.mobs = &mobs;
        frame_passes.overlay = &overlay;
        frame_passes.hud = &passes.hud();
        frame_passes.drops = &drops; frame_passes.world = streamed ? &streamed->chunk_map() : nullptr;
        frame_passes.inventory = &inventory;
        frame_passes.aim = &aim;
        frame_passes.camera = &camera;
        frame_passes.edit = &edit_input;
        frame_passes.post = &resources.post;
        detail::attach_hand(frame_passes, resources, context);
        FrameStats second;
        FrameStats total;
        // The first frames are the upload, not frames: skip two before measuring.
        int32_t warmup_frames = 2;
        detail::start_audio(options.audio, options.audio_probe, options.audio_play);
        passes.hud().attach_window(window);
        // The debug overlays' starting state: the launch flags, which F3+B and F3+H then
        // toggle at runtime the way the game's tools do.
        passes.hud().set_debug_marks(options.chunk_borders, options.hitboxes);
        // The screens the run starts with, in the order they must come in (vk_scene_seed.hpp).
        detail::seed_startup_screens(passes.hud(), run_launcher.table, options, stream_rd);
        bool pond_done = false;
        int32_t fps_cap = 0;
        // The loop's scripted steps: the paste, the fill demo, the deferred chat script, the
        // bucket's item swap and the texture re-upload, out of this file (vk_scene_hand.hpp).
        detail::FrameScripts scripts = detail::make_frame_scripts(
            options, paste, &texture_reload, streamed ? &streamed->block_editor() : nullptr,
            camera, streamed.get(), body.get(), passes.hud(), inventory, edit_input, textures,
            context, *window);
        float cover_fade = 0.0f;
        farlands::ui::BootPhase boot_phase = farlands::ui::BootPhase::kConfig;
        float look_sensitivity = run_launcher.settings.look_sensitivity;
        uint32_t presented_frames = 0;
        detail::HandState hand_state;
        // After the loop this still holds the last frame's view-projection.
        float view_projection[16] = {};
        while (have_world && !window->should_close()) {
            const double frame_start_s = window->now();
            // Polling is a win32 message pump: at ~1000 fps it is ~14% of the
            // frame for input nobody can react to faster than the display
            // refreshes. Every fourth frame still polls at ~250 Hz, which is
            // faster than any panel; queued characters and resizes are
            // dispatched in the batch, not lost.
            if ((presented_frames & 3u) == 0u) {
                window->poll_events();
            }
            input_script.update(window->now(), *window);
            passes.hud().input().poll(*window);
            const double now = clock.now(window->now());
            const double dt = clock.dt(window->now());
            detail::frame_debug(passes.hud(), window, dt);
            // F is the game's fly toggle: `fly_mode_` on the body (the `--fly` rig is body-less).
            if (body != nullptr && passes.hud().take_fly_toggle()) body->set_fly(!body->fly_mode());
            passes.hud().set_dead(body != nullptr && body->dead());
            detail::maybe_kill_first(mobs, drops, options.mob_kill);
            detail::feed_hurt(passes.hud(), body.get());
            passes.hud().handle_keys(window, inventory, held_block);
            detail::sync_panel_blur(resources.post, detail::blur_screen_open(passes.hud()),
                                    window);
            if (body != nullptr) detail::maybe_respawn(*body, passes.hud());
            // What the title's own input asked for: QUIT, PLAY, or the settings screen.
            const bool title_before = run_launcher.title_up;
            run_launcher.title_up = run_launcher.frame(passes.hud().launcher(), *window,
                                                      passes.hud().menu());
            cover_fade = detail::advance_title_cover(passes.hud().launcher(), title_before,
                                                    run_launcher.title_up, cover_fade, dt);
            detail::step_capture(*window, passes.hud(), body.get(), free_fly,
                                 run_launcher.title_up);
            if (streamed) {
                // Whatever the menu changed this frame, applied to the knobs that own it.
                const MenuKnobs knobs{&device, &env, streamed.get(), &look_sensitivity, window,
                                      &passes.hud().input(), &run_launcher.settings,
                                      &run_launcher.settings_dirty, &run_launcher.table,
                                      &run_launcher.table_applied, &passes.clouds(), &overlay,
                                      &passes.hud(), &fps_cap, &resources.post, &textures};
                apply_menu_changes(passes.hud().menu(), knobs);
                run_launcher.save_if_dirty(passes.hud().menu());
            }
            if (run_launcher.title_up) {
                // No player over the title: the world drifts behind it instead.
                detail::launcher_orbit(camera, dt);
            } else if (body != nullptr) {

                // Spawn, drive and report are the body's own (vk_player.cpp); the
                // driver hands it the world it collides in and the camera it fills.
                player_drive.world_settled = streamed->totals().settled;
                // A screen owns the input: the game's `inventory_open_ || table_menu_open_ ||
                // chat_open_ || settings_open_ || wand_menu_open_` gate, which is V1's
                // `screen_open`.
                player_drive.ui_open = passes.hud().screen_open();
                body->drive(window, passes.hud().input(), now, dt, camera, streamed->chunk_map(),
                            streamed->collision_resolver(), player_drive);
            } else {
                detail::update_camera(window, passes.hud().input(), camera, dt,
                                      passes.hud().screen_open());
            }
            // Straight along +X, only as far as this frame's own dt allows.
            flight.step(camera, dt, streamed ? streamed->totals().settled : warmup_frames <= 0);
            const Window::LookDelta look_delta =
                detail::apply_mouse_look(*window, camera, look_sensitivity);
            hand_state.look_dx = look_delta.dx; hand_state.look_dy = look_delta.dy;
            // The streamed world's whole frame -- edit and goblin key, the world's tick, the
            // scripts, the drops, the mobs, the debug marks, the pond and the boot rows --
            // lives in vk_scene_hand.cpp.
            detail::StreamedTick tick{&passes.hud(), window, streamed.get(), &inventory,
                                      &camera, body.get(), &options, held_block, now, dt,
                                      presented_frames, &edit_input, &mobs, &overlay, &paste,
                                      &drops, &scripts, &bounds, run_launcher.title_up,
                                      &boot_phase, &pond_done, &resources.viewmodel,
                                      &resources.third_person};
            detail::streamed_world_tick(tick, aim);
            // The camera the picture is drawn with: the eye has already done the aiming
            // above, and third person only moves the view back along the same look ray.
            if (passes.hud().take_third_person_toggle()) detail::toggle_camera_view(camera);
            detail::update_hand(resources.viewmodel, resources.chips, resources.third_person,
                                inventory, camera, body.get(), free_fly, dt, edit_input,
                                hand_state, streamed ? &streamed->block_editor() : nullptr, &passes.hud(), streamed ? &streamed->chunk_map() : nullptr, options.pose_clone, options.dummy_ahead);
            // The pose clone's own keys (`pose_clone_debug.cpp:62-77`): K toggles the frozen
            // body, P plans a route from it to the player -- or clears it -- and L flips
            // the overlay. Edges are tracked inside, like the goblin key's.
            detail::update_pose_clone_keys(window, passes.hud(),
                                           streamed ? &streamed->chunk_map() : nullptr,
                                           body.get(), camera, resources.third_person);

            detail::step_frame_scripts(scripts);
            if (!context.begin_frame(frame)) {
                window->framebuffer_size(width, height);
                if (width > 0 && height > 0) {
                    context.resize(width, height);
                }
                continue;
            }
            device.begin_frame(frame);
            // Jitter and the view-projection first: the environment upload below carries
            // the matrix the chunk and water shaders project with. Jitter moves only the
            // camera's jitter offsets, not the eye the environment reads.
            const float aspect = frame.extent.height > 0
                                     ? static_cast<float>(frame.extent.width) /
                                           static_cast<float>(frame.extent.height)
                                     : 1.0f;
            detail::apply_camera_jitter(camera, resources.post, static_cast<double>(now));
            detail::view_projection(view_projection, camera, aspect);
            // The environment for this frame: the held item's light claim, the glow at the
            // body's feet, the clock's advance and the two uniform pushes (vk_scene_hand.cpp).
            detail::update_frame_environment(env, environment, passes.clouds(), dt, camera,
                                             body.get(), free_fly, inventory,
                                             &passes.hud().launcher(), view_projection);
            frame_passes.cmd = frame.cmd;
            frame_passes.extent = frame.extent;
            frame_passes.view_projection = view_projection;
            frame_passes.seconds = static_cast<float>(now);
            frame_passes.sun_direction = env.frame().sun_direction;
            frame_passes.health = body ? body->health() : 20;
            frame_passes.air = body ? body->air_ticks() : 300;
            detail::draw_full_frame(context, frame_passes, frame, culling);
            if (!context.end_frame()) {
                window->framebuffer_size(width, height);
                if (width > 0 && height > 0) {
                    context.resize(width, height);
                }
                continue;
            }

            ++presented_frames;
            shot_burst_frame(context, presented_frames);
            const int32_t drawn = static_cast<int32_t>(device.drawn_surfaces());
            detail::feed_debug(passes.hud(), camera,
                               streamed ? streamed->render_distance() * 2 + 1 : 0, drawn, stream_rd,
                               frame.delta_ms, frame.gpu_ms, drawn, streamed.get(),
                               env.cycle().get_time());
            detail::feed_pages(passes.hud(), mobs, camera, frame.delta_ms, frame.gpu_ms, drawn,
                               streamed.get(), now, env,
                               static_cast<int32_t>(inventory.get_selected_block()));

            // Warm-up and the fill are not the flight's worst case.
            const bool measuring = streamed ? streamed->totals().settled : warmup_frames <= 0;
            if (!measuring) {
                if (!streamed && warmup_frames > 0) --warmup_frames;
            } else if (frame.delta_ms > 0.0) {
                const uint32_t draws = device.drawn_surfaces();
                const uint32_t vertices = device.drawn_vertices();
                const uint32_t triangles = device.drawn_triangles();
                const uint32_t tested = device.tested_surfaces();
                const uint32_t culled = device.culled_surfaces();
                const uint32_t unbounded = device.unbounded_surfaces();
                second.add(frame.delta_ms, frame.gpu_ms, draws, vertices, triangles, tested,
                           culled, unbounded, context.last_gpu_passes(), device.frame_geometry());
                total.add(frame.delta_ms, frame.gpu_ms, draws, vertices, triangles, tested,
                          culled, unbounded, context.last_gpu_passes(), device.frame_geometry());
            }
            if (second.wall_ms >= 1000.0) {
                print_stats("1s:", second, bounds, false, &context);
                second = FrameStats{};
                if (streamed) streamed->print_perf_window();
            }
            if (flight.finished ||
                (options.frames > 0 && static_cast<int32_t>(total.frames) >= options.frames)) {
                window->request_close();
            }
            detail::pace_frame(frame_start_s, passes.hud().menu().frame_cap(fps_cap), *window);
        }

        context.wait_frame();
        // After the frame wait: the shot first in the log, and all three in vk_capture.cpp.
        write_run_shots(context, frame_passes, presented_frames, options.shot, options.shot_alt,
                        options.shot_control, streamed.get(), options.clock_pinned);
        detail::print_run_tail(streamed.get(), inventory, options, camera, flight.start_x, flight.frames, total.frames, view_projection);
        drops.print_summary();
        mobs.print_summary();
        // The session trace's own file under the `--user` directory; a no-op without a body.
        detail::nav_trace::write_session((options.user_dir + "/nav_trace.txt").c_str());
        if (body) body->print_summary();
        print_stats("ran", total, bounds, true, &context);
        integrity_drops = device.integrity_drops();
    }

    resources.destroy();
    context.destroy();
    return detail::validation_exit_code(code, options.validation_strict, integrity_drops);
}

} // namespace vk1
