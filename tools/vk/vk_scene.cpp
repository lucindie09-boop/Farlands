// The V1 driver: the camera, the input, and the frame loop.
//
// The loop is the shape the engine uses: one place begins a frame, everything
// that draws records into it, one place ends it. What is different is that the
// camera is a struct here instead of a node, which is exactly the seam V1 is
// measuring -- the godot backend reads a Camera3D, this one is handed a matrix.

#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_scene_stats.hpp"

#include "core/block_types.hpp"
#include "core/chunk_coords.hpp"
#include "core/shard_lock.hpp"
#include "tools/vk/vk_capture.hpp"
#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_edit.hpp"
#include "tools/vk/vk_environment.hpp"
#include "tools/vk/vk_options.hpp"
#include "tools/vk/vk_overlay.hpp"
#include "tools/vk/vk_pipeline.hpp"
#include "tools/vk/vk_player.hpp"
#include "tools/vk/vk_render_device.hpp"
#include "tools/vk/vk_sky.hpp"
#include "tools/vk/vk_platform.hpp"
#include "tools/vk/vk_pond.hpp"
#include "tools/vk/vk_scene_passes.hpp"
#include "tools/vk/vk_water.hpp"
#include "tools/vk/vk_stream.hpp"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

namespace vk1 {

namespace {

// The flags live in vk_options.hpp: what the command line asks for is not the frame
// loop's business, and this file is at its line cap.
using detail::Options;
using detail::parse_options;

const char* present_mode_name(VkPresentModeKHR mode) {
    switch (mode) {
        case VK_PRESENT_MODE_IMMEDIATE_KHR: return "immediate";
        case VK_PRESENT_MODE_MAILBOX_KHR: return "mailbox";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "fifo-relaxed";
        default: return "fifo";
    }
}

void print_stats(const char* label, const FrameStats& stats, const detail::SceneBounds& bounds) {
    std::printf("[v1] %s %u frames: %.2f ms avg, %.2f ms worst, gpu %.2f ms avg, gpu %.2f ms "
                "worst; %d columns, %d chunks, %d surfaces, %u draw calls, %u vertices, "
                "%u triangles\n",
                label, stats.frames, stats.average(), stats.worst_ms, stats.gpu_average(),
                stats.gpu_worst_ms, bounds.columns, bounds.chunks, bounds.surfaces, stats.draws,
                stats.vertices, stats.triangles);
    // The hitch line, separate from the one above so an existing reader of the `ran`
    // line keeps parsing what it always did. Percentages as well as counts, because
    // 3 frames out of 300 and 3 out of 30,000 are different builds.
    const double over_60 = stats.frames > 0 ? 100.0 * static_cast<double>(stats.over_60hz)
                                                  / static_cast<double>(stats.frames)
                                            : 0.0;
    const double over_30 = stats.frames > 0 ? 100.0 * static_cast<double>(stats.over_30hz)
                                                  / static_cast<double>(stats.frames)
                                            : 0.0;
    std::printf("[v1] hitches: %u of %u frames over 16.7 ms (%.1f%%), %u over 33.3 ms (%.1f%%), "
                "worst %.2f ms\n",
                stats.over_60hz, stats.frames, over_60, stats.over_30hz, over_30, stats.worst_ms);
    // What the frustum test did with the chunk surfaces this frame: how many it looked
    // at and how many it skipped. A separate line rather than new fields on `ran`, so an
    // existing reader of that line keeps parsing it.
    if (stats.tested > 0) {
        const double culled_pct = 100.0 * static_cast<double>(stats.culled)
                                  / static_cast<double>(stats.tested);
        std::printf("[v1] cull: %u of %u chunk surfaces culled (%.1f%%), %u drawn\n",
                    stats.culled, stats.tested, culled_pct, stats.draws);
    }
    // A mesh with no box is drawn unconditionally: it is never tested, so it is not in
    // the percentage above. Printed only when there are some -- the line exists to say
    // what the ratio does not cover, not to add a zero to every run.
    if (stats.unbounded > 0) {
        std::printf("[v1] no-bounds: %u chunk surfaces drawn without a cull test\n",
                    stats.unbounded);
    }
    // The other half of the shard telemetry: how long the exclusive sections were
    // HELD, split by the work that held them. A reader's wait is one view of the same
    // contention; if the holds come back short while readers waited milliseconds, the
    // section is not the problem and the wait is queueing or scheduling instead.
    {
        uint64_t holds[3 * VoxelEngine::shard_writer::kKindCount];
        VoxelEngine::shard_hold::drain(holds);
        char line[320];
        VoxelEngine::shard_hold::format(holds, line, sizeof(line));
        std::printf("[v1] %s\n", line);
    }
    std::fflush(stdout);
}

// The window's user pointer is the context, so the resize callback can reach it
// without a global.
void on_framebuffer_resized(GLFWwindow* window, int width, int height) {
    auto* context = static_cast<Context*>(glfwGetWindowUserPointer(window));
    if (context != nullptr && width > 0 && height > 0) {
        context->resize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
    }
}

} // namespace

int run(GLFWwindow* window, int argc, char** argv) {
    const Options options = parse_options(argc, argv);
    const char* shader_dir = options.shader_dir;

    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window, &width, &height);

    Context context;
    // Before create(): the swapchain is built inside it, so the mode has to be
    // chosen by then.
    if (!options.vsync) {
        context.prefer_present_mode(VK_PRESENT_MODE_MAILBOX_KHR);
    }
    // Also before create(): the instance is made there, and the layer is an
    // instance-level choice.
    if (!options.validation) {
        context.set_validation_enabled(false);
    }
    if (!context.create(window, static_cast<uint32_t>(width), static_cast<uint32_t>(height))) {
        std::fprintf(stderr, "vulkan_v1: no usable Vulkan device or swapchain\n");
        context.destroy();
        return 2;
    }
    glfwSetWindowUserPointer(window, &context);
    glfwSetFramebufferSizeCallback(window, on_framebuffer_resized);
    // Which mode was actually created, not which one was asked for: a surface that
    // does not offer mailbox silently stays on fifo, and a frame time reported
    // without that line would be blamed on the wrong thing.
    std::printf("[v1] present %s, gpu timestamps %s\n", present_mode_name(context.present_mode()),
                context.has_gpu_timestamps() ? "on" : "off");
    std::fflush(stdout);

    TextureArray textures;
    if (!textures.create(context)) {
        std::fprintf(stderr, "vulkan_v1: could not create the texture array\n");
        context.destroy();
        return 3;
    }
    // The frame environment: the hour, the sun, the fog and the eye. One block of nine
    // vec4s, read by the chunk pipeline at set 1 and by the sky at its own set 1.
    EnvironmentBuffer environment;
    if (!environment.create(context)) {
        std::fprintf(stderr, "vulkan_v1: could not create the environment buffer\n");
        textures.destroy();
        context.destroy();
        return 3;
    }
    ChunkPipeline pipeline;
    if (!pipeline.create(context, textures.descriptor_set_layout(),
                         environment.descriptor_set_layout(), shader_dir)) {
        std::fprintf(stderr, "vulkan_v1: could not create the chunk pipeline (shaders in '%s'?)\n",
                     shader_dir);
        textures.destroy();
        context.destroy();
        return 4;
    }

    // The passes over the world: the water material, the clouds and the HUD, created
    // together (vk_scene_passes.hpp). The water is the game's second world material
    // and is installed on the device before any mesh exists; the HUD is drawn last.
    detail::ScenePasses passes;
    std::string passes_why;
    if (!passes.create(context, textures.descriptor_set_layout(),
                       environment.descriptor_set_layout(), shader_dir, passes_why)) {
        std::fprintf(stderr, "vulkan_v1: %s\n", passes_why.c_str());
        pipeline.destroy();
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 4;
    }

    // The block outline and the crosshair. Refused as a whole rather than half drawn: an
    // aim mark without its reticle is not what was asked for.
    Overlay overlay;
    if (!overlay.create(context, shader_dir)) {
        std::fprintf(stderr, "vulkan_v1: could not create the overlay pipeline\n");
        pipeline.destroy();
        textures.destroy();
        context.destroy();
        return 5;
    }
    SkyPass sky;
    if (!sky.create(context, environment.descriptor_set_layout(), shader_dir)) {
        std::fprintf(stderr, "vulkan_v1: could not create the sky pipeline\n");
        overlay.destroy();
        pipeline.destroy();
        environment.destroy();
        textures.destroy();
        context.destroy();
        return 5;
    }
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

    int code = 0;
    {
        // The device is scoped: it holds pipelines and buffers owned by the
        // objects above it, so it has to die before them, not at the end of run().
        VulkanRenderDevice device(context, pipeline, textures);
        // Before the streaming world builds its meshes: the updater's material source
        // reads the water's id from the device, and a mesh built before it existed would
        // wear the chunk pipeline and draw a lake as if it were stone.
        device.set_water_pipeline(&passes.water());
        // Before the region is uploaded, so the frames after it are the tiny ones.
        if (options.draw_tiny) {
            device.set_draw_tiny(true);
        }
        // Before anything is uploaded, so the whole run is either culled or not and
        // the two are the same binary: `--nocull` is the A/B pair for the draw count.
        if (!options.cull) {
            device.set_culling_enabled(false);
        }
        // Two shapes of run. The region mode is the original one: build a fixed
        // neighbourhood once, then draw it. The streaming mode hands the work to
        // the game's own world and mesh code and keeps the ring around the camera.
        std::unique_ptr<detail::StreamedWorld> streamed;
        detail::SceneBounds bounds;
        bool have_world = true;
        const int32_t stream_rd = options.columns > 0 ? options.columns : 4;
        // Declared before the start call because the far field's presenter raises the
        // camera's far plane from it; its position is set once the world shape is known.
        detail::Camera camera;
        // The hour and the fog, from the world's own radius: the fog ends inside the
        // ring (render::fog_end), so its edge is what the fog hides.
        detail::Environment env(static_cast<float>(stream_rd) *
                                    static_cast<float>(VoxelEngine::CHUNK_WIDTH),
                                options.noise);
        device.set_environment_set(environment.descriptor_set());
        if (options.stream) {
            streamed = std::make_unique<detail::StreamedWorld>();
            std::string why;
            if (!streamed->start(device, stream_rd, options.far, camera, shader_dir, why)) {
                std::fprintf(stderr, "vulkan_v1: %s\n", why.c_str());
                have_world = false;
                code = 5;
            } else {
                if (!streamed->load_inventory(inventory)) detail::Hud::seed(inventory);
                std::printf("[v1] stream: render distance %d chunks, %d worker threads\n",
                            stream_rd, streamed->worker_count());
                std::fflush(stdout);
            }
        } else {
            bounds = detail::build_chunks(device, options.columns);
        }

        if (options.stream) {
            // Above the terrain and looking down the flight line. The ring the
            // updater fills comes from the terrain's own surface band, not from
            // this height, so the camera only has to be clear of the ground.
            camera.x = 0.0f;
            camera.y = 300.0f;
            camera.z = 0.0f;
            camera.pitch = -20.0f * detail::kDegreesToRadians;
        } else {
            camera.x = bounds.centre_x;
            camera.z = bounds.centre_z + 40.0f;
            camera.y = bounds.surface_y + 20.0f;
            camera.pitch = -20.0f * detail::kDegreesToRadians;
        }
        // AFTER the modes, so `--cam` has the last word. It was written before them once
        // and `--stream` overwrote it: an up-look and a down-look from 600 blocks apart
        // came back as identical frames, which the row profile made obvious and the
        // sweep did not, because both of its pictures were the same wrong view.
        if (options.cam_fields >= 1) camera.yaw = options.cam[0] * detail::kDegreesToRadians;
        if (options.cam_fields >= 2) camera.pitch = options.cam[1] * detail::kDegreesToRadians;
        if (options.cam_fields >= 3) camera.x = options.cam[2];
        if (options.cam_fields >= 4) camera.z = options.cam[3];
        if (options.cam_fields >= 5) camera.y = options.cam[4];
        // The player body, when asked for. `--fly`'s scripted flight owns the camera
        // outright, so the two cannot both drive it; the fly run wins and says so.
        std::unique_ptr<detail::PlayerBody> body;
        if (options.player && streamed && !options.fly) {
            body = std::make_unique<detail::PlayerBody>();
        } else if (options.player) {
            std::fprintf(stderr, "vulkan_v1: --player needs --stream and cannot be combined with --fly\n");
        }
        // F hands the camera back to the fly rig and back to the body, without losing
        // either position: the body keeps walking from where it stood.
        bool free_fly = body == nullptr;
        bool f_was_down = false;
        detail::PlayerBody::DriveOptions player_drive;
        player_drive.demo = options.player_demo;
        player_drive.demo_yaw = options.demo_yaw * detail::kDegreesToRadians;
        // The selection ray and the two buttons' edges, kept across frames.
        detail::AimResult aim;
        detail::EditInput edit_input;

        // A fixed distance per second, not per frame: a per-frame step covers more
        // ground on a faster build, so the two engines' hitch counts would describe
        // different loads. 32 blocks/s is what probes/probe_fly.gd flies at too.
        constexpr float kFlyBlocksPerSecond = 32.0f;
        const float flew_start_x = camera.x;
        uint32_t flew_frames = 0;

        FrameTarget frame;
        // The camera's timestep comes from the wall clock, not from the device's
        // frame timer: on the first frame there is no previous one to measure.
        double last_time = glfwGetTime();
        FrameStats second;
        FrameStats total;
        // The context's frame timer is reset before the region is built, so the
        // first frame's delta is the BUILD time, not a frame. Skipping two frames
        // (that one and the pipeline's first use) keeps a 5.8 s upload out of the
        // average and out of the worst case.
        int32_t warmup_frames = 2;
        passes.hud().startup_screens(options.inventory, options.chat, options.menu,
                                     options.columns);
        bool pond_done = false;
        // Frames the swapchain actually presented. `--shot` reads the image one of them
        // wrote, so a run that closed before its first frame has nothing to capture.
        uint32_t presented_frames = 0;
        while (have_world && !glfwWindowShouldClose(window)) {
            glfwPollEvents();
            if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
            const double now = glfwGetTime();
            // A resize or a drag can stall for far longer than a frame; capping the
            // step keeps the camera from teleporting when it resumes.
            const double dt = std::min(now - last_time, 0.1);
            last_time = now;
            if (body != nullptr) {
                const bool f_down = glfwGetKey(window, GLFW_KEY_F) == GLFW_PRESS;
                if (f_down && !f_was_down) free_fly = !free_fly;
                f_was_down = f_down;
            }
            passes.hud().handle_keys(window, inventory, held_block);
            if (body != nullptr && !free_fly) {

                // Spawn, drive and report are the body's own (vk_player.cpp); the
                // driver hands it the world it collides in and the camera it fills.
                player_drive.world_settled = streamed->totals().settled;
                body->drive(window, now, dt, camera, streamed->chunk_map(),
                            streamed->collision_resolver(), player_drive);
            } else {
                detail::update_camera(window, camera, dt);
            }
            if (options.fly) {
                // Straight along +X, only as far as this frame's own dt allows.
                camera.x += kFlyBlocksPerSecond * static_cast<float>(dt);
                ++flew_frames;
            }
            // Aiming and editing, after the camera has moved and before the frame is
            // recorded, through the game's own editor: `raycast_from_ray` for the eye ray
            // and `place_block` for the write, so V1 has no second rule for either.
            if (streamed && options.edit) {
                aim = detail::edit_frame(window, streamed->block_editor(), camera, held_block,
                                         body.get(), options.player_demo, now, edit_input);
            }
            if (streamed) {
                // The game's own update, for this frame, at this camera position.
                streamed->tick(camera, dt);
                // The pond, once the fill has settled: a lake poured into the world's own
                // top layer through the editor (tools/vk/vk_pond.hpp). Its chunks remesh on
                // the next tick, so the frames after this one are the ones that show it.
                if (streamed->totals().settled) {
                    detail::pour_once(streamed->block_editor(), streamed->chunk_map(), camera,
                                      options.pond, options.cam_fields > 0, pond_done);
                }
                const detail::StreamTotals totals = streamed->totals();
                bounds.columns = stream_rd * 2 + 1;
                bounds.chunks = totals.resident_chunks;
                bounds.surfaces = totals.surfaces;
            }

            if (!context.begin_frame(frame)) {
                glfwGetFramebufferSize(window, &width, &height);
                if (width > 0 && height > 0) {
                    context.resize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
                }
                continue;
            }
            device.begin_frame(frame);
            // The environment for this frame: the eye is the camera, which is the body's
            // eye when the body drives.
            env.update(dt, farlands::Vec3{camera.x, camera.y, camera.z});
            environment.update(env.frame());
            passes.clouds().update_environment(env.frame());
            float view_projection[16];
            const float aspect = frame.extent.height > 0
                                     ? static_cast<float>(frame.extent.width) /
                                           static_cast<float>(frame.extent.height)
                                     : 1.0f;
            detail::view_projection(view_projection, camera, aspect);
            device.set_view_projection(view_projection);
            // The sky first, as the background: one full-screen triangle, no depth, so
            // the chunks drawn after it are what decides every pixel they cover.
            sky.draw(frame.cmd, camera, frame.extent, environment.descriptor_set());
            // The clouds go on next, and the terrain after them: the sheet writes no
            // depth, so whatever is nearer -- a hill -- draws over it.
            passes.clouds().draw(frame.cmd, view_projection, camera.x, camera.z,
                                 static_cast<float>(glfwGetTime()));
            device.flush();
            // The marks go on after the world, so the outline is hidden by terrain in
            // front of it and the reticle is not occluded by anything.
            overlay.draw_frame(frame.cmd, view_projection, frame.extent, aim.hit, aim.position.x,
                               aim.position.y, aim.position.z);
            // The HUD last of all, over everything the world and the marks drew.
            passes.hud().frame(frame.extent, inventory);
            passes.hud().draw(frame.cmd, textures.descriptor_set());
            if (!context.end_frame()) {
                glfwGetFramebufferSize(window, &width, &height);
                if (width > 0 && height > 0) {
                    context.resize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
                }
                continue;
            }

            ++presented_frames;
            // The first frame has no previous frame to measure, and the first few
            // after it are still paying for pipeline and shader warm-up. A streamed
            // run waits for the fill as well: those frames are terrain arriving, not
            // frames a player would call stutters, and counting them would put a
            // 300 ms boot frame in the flight's worst case.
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
                second.add(frame.delta_ms, frame.gpu_ms, draws, vertices, triangles, tested, culled,
                           unbounded);
                total.add(frame.delta_ms, frame.gpu_ms, draws, vertices, triangles, tested, culled,
                          unbounded);
            }
            if (second.wall_ms >= 1000.0) {
                print_stats("1s:", second, bounds);
                second = FrameStats{};
            }
            if (options.frames > 0 && static_cast<int32_t>(total.frames) >= options.frames) {
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
        }

        context.wait_idle();
        // After the idle wait, so it reads the frame the last frame presented and finished
        // writing; before the summaries, so the shot line comes first in a scripted log.
        // Both shots live in vk_capture.cpp: they re-enter the frame loop, which is not
        // this function's business.
        write_run_shots(context, device, frame, camera, presented_frames, options.shot,
                        options.shot_alt);
        if (streamed) {
            streamed->save_state(inventory);
            streamed->print_summary();
            if (options.find_water) streamed->print_water();
            if (options.block_at[0] >= 0) {
                streamed->print_block(options.block_at[0], options.block_at[1],
                                      options.block_at[2]);
            }
        }
        if (body) body->print_summary();
        if (options.fly) {
            detail::print_flight_summary(camera, flew_start_x, flew_frames, total.frames,
                                         kFlyBlocksPerSecond);
        }
        print_stats("ran", total, bounds);
    }

    passes.destroy();
    sky.destroy();
    overlay.destroy();
    environment.destroy();
    pipeline.destroy();
    textures.destroy();
    context.destroy();
    return code;
}

} // namespace vk1
