// The V1 driver: the camera, the input, and the frame loop.
//
// The loop is the shape the engine uses: one place begins a frame, everything
// that draws records into it, one place ends it. What is different is that the
// camera is a struct here instead of a node, which is exactly the seam V1 is
// measuring -- the godot backend reads a Camera3D, this one is handed a matrix.

#include "tools/vk/vk_scene.hpp"

#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_pipeline.hpp"
#include "tools/vk/vk_render_device.hpp"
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
namespace detail {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegreesToRadians = kPi / 180.0f;

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

Vec3 cross(Vec3 a, Vec3 b) {
    return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// out = a * b, for column-major matrices: element (row r, column c) is m[c * 4 + r],
// which is GLSL's mat4 memory order and the order both `set_view_projection` and
// the push constant take.
void multiply(float out[16], const float a[16], const float b[16]) {
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) sum += a[k * 4 + r] * b[c * 4 + k];
            out[c * 4 + r] = sum;
        }
    }
}

// The camera's basis: forward from yaw and pitch, right horizontal, up from the
// two. Yaw 0 looks down -Z, which is the engine's own convention for a camera
// looking along its -Z axis.
void camera_axes(const Camera& camera, Vec3& forward, Vec3& right, Vec3& up) {
    const float cy = std::cos(camera.yaw);
    const float sy = std::sin(camera.yaw);
    const float cp = std::cos(camera.pitch);
    const float sp = std::sin(camera.pitch);
    forward = Vec3{sy * cp, sp, -cy * cp};
    // cross(forward, world up), which stays well defined because pitch is clamped
    // short of straight up and straight down.
    right = Vec3{-forward.z, 0.0f, forward.x};
    const float length = std::sqrt(dot(right, right));
    if (length > 0.0f) {
        right = Vec3{right.x / length, right.y / length, right.z / length};
    }
    up = cross(right, forward);
}

} // namespace

void view_projection(float out[16], const Camera& camera, float aspect) {
    // Vulkan's clip space differs from OpenGL's in two ways that both bite: Y
    // points DOWN (so the projection's Y term is negated) and depth runs 0..1
    // rather than -1..1 (so the depth row is the 0..1 one). Getting either wrong
    // gives an upside-down picture or a blank one, so both are written out here
    // instead of being copied from a GL tutorial.
    const float fov_y = 70.0f * kDegreesToRadians;
    const float near_plane = 0.1f;
    const float far_plane = 2000.0f;
    const float focal = 1.0f / std::tan(fov_y * 0.5f);

    float projection[16] = {0.0f};
    projection[0] = focal / (aspect > 0.0f ? aspect : 1.0f);
    projection[5] = -focal; // the Vulkan Y flip
    projection[10] = far_plane / (near_plane - far_plane);
    projection[11] = -1.0f;
    projection[14] = (near_plane * far_plane) / (near_plane - far_plane);

    Vec3 forward;
    Vec3 right;
    Vec3 up;
    camera_axes(camera, forward, right, up);
    const Vec3 eye{camera.x, camera.y, camera.z};

    // A right-handed view matrix: its rows are the camera's axes and its
    // translation is those axes dotted with the eye, negated. Column-major, so
    // each of those rows is written down one column at a time.
    float view[16] = {0.0f};
    view[0] = right.x;
    view[1] = up.x;
    view[2] = -forward.x;
    view[4] = right.y;
    view[5] = up.y;
    view[6] = -forward.y;
    view[8] = right.z;
    view[9] = up.z;
    view[10] = -forward.z;
    view[12] = -dot(right, eye);
    view[13] = -dot(up, eye);
    view[14] = dot(forward, eye);
    view[15] = 1.0f;

    multiply(out, projection, view);
}

void update_camera(GLFWwindow* window, Camera& camera, double dt) {
    const auto held = [window](int key) { return glfwGetKey(window, key) == GLFW_PRESS; };
    const float step = static_cast<float>(dt) * (held(GLFW_KEY_LEFT_SHIFT) ? 120.0f : 24.0f);

    Vec3 forward;
    Vec3 right;
    Vec3 up;
    camera_axes(camera, forward, right, up);
    (void)up; // the fly camera moves along forward and right only
    if (held(GLFW_KEY_W)) {
        camera.x += forward.x * step;
        camera.y += forward.y * step;
        camera.z += forward.z * step;
    }
    if (held(GLFW_KEY_S)) {
        camera.x -= forward.x * step;
        camera.y -= forward.y * step;
        camera.z -= forward.z * step;
    }
    if (held(GLFW_KEY_D)) {
        camera.x += right.x * step;
        camera.z += right.z * step;
    }
    if (held(GLFW_KEY_A)) {
        camera.x -= right.x * step;
        camera.z -= right.z * step;
    }
    if (held(GLFW_KEY_SPACE)) camera.y += step;
    if (held(GLFW_KEY_LEFT_CONTROL)) camera.y -= step;

    // Looking with the arrow keys rather than a captured mouse: keyboard-only is
    // the smaller surface and needs no cursor state on any platform.
    const float look = static_cast<float>(dt) * 1.5f;
    if (held(GLFW_KEY_LEFT)) camera.yaw -= look;
    if (held(GLFW_KEY_RIGHT)) camera.yaw += look;
    if (held(GLFW_KEY_UP)) camera.pitch += look;
    if (held(GLFW_KEY_DOWN)) camera.pitch -= look;
    camera.pitch = std::clamp(camera.pitch, -89.0f * kDegreesToRadians, 89.0f * kDegreesToRadians);
}

} // namespace detail

namespace {

// What the command line can ask for. Defaults are the shipped behaviour: vsync on
// (a swapchain a user never sees tear), the driver's own region, no frame limit.
struct Options {
    const char* shader_dir = "bin/vk";
    int32_t columns = 0;    // 0 = the driver's default
    int32_t frames = 0;     // 0 = until the window closes
    bool vsync = true;
    bool validation = true;  // a measurement turns the layer's own cost off
    bool draw_tiny = false;  // same draw calls, three indices each
    // Stream through the game's ChunkWorld/WorldUpdater/MeshManager instead of
    // building the fixed region once. `columns` becomes the render distance in
    // chunks, which is the same knob the game's RD setting turns.
    bool stream = false;
    // A scripted straight-line flight: a still camera never asks the updater for a
    // new ring, so a hitch count taken without it would be a count of nothing.
    bool fly = false;
};

// The flags are the measurement harness, so they are parsed here rather than in
// main: `main` owns the window and nothing else.
Options parse_options(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (std::strcmp(arg, "--novsync") == 0) {
            options.vsync = false;
        } else if (std::strcmp(arg, "--chunks") == 0 && i + 1 < argc) {
            options.columns = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--frames") == 0 && i + 1 < argc) {
            options.frames = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--novalidation") == 0) {
            options.validation = false;
        } else if (std::strcmp(arg, "--draw-tiny") == 0) {
            options.draw_tiny = true;
        } else if (std::strcmp(arg, "--stream") == 0) {
            options.stream = true;
        } else if (std::strcmp(arg, "--fly") == 0) {
            options.fly = true;
        } else if (arg[0] != '-') {
            options.shader_dir = arg;
        }
    }
    return options;
}

const char* present_mode_name(VkPresentModeKHR mode) {
    switch (mode) {
        case VK_PRESENT_MODE_IMMEDIATE_KHR: return "immediate";
        case VK_PRESENT_MODE_MAILBOX_KHR: return "mailbox";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "fifo-relaxed";
        default: return "fifo";
    }
}

// One run's frame times. Wall time is what the loop saw; GPU time is the frame's
// own timestamps, so the two together say whether a frame is waiting on the GPU or
// on the display.
struct FrameStats {
    uint32_t frames = 0;
    double wall_ms = 0.0;
    double worst_ms = 0.0;
    double gpu_ms = 0.0;
    double gpu_worst_ms = 0.0;
    uint32_t draws = 0;
    uint32_t vertices = 0;
    uint32_t triangles = 0;
    // The average and the worst frame say nothing about how often a frame is slow, and
    // "fly without hitches" is a question about the count, not the mean. Two fixed
    // thresholds rather than a flag: 16.7 ms is one frame at 60 Hz and 33.3 ms is two,
    // so a run says how many frames a player would have felt as a stutter.
    uint32_t over_60hz = 0;
    uint32_t over_30hz = 0;

    void add(double frame_ms, double frame_gpu_ms, uint32_t frame_draws, uint32_t frame_vertices,
             uint32_t frame_triangles) {
        ++frames;
        wall_ms += frame_ms;
        worst_ms = std::max(worst_ms, frame_ms);
        if (frame_ms > 16.67) ++over_60hz;
        if (frame_ms > 33.33) ++over_30hz;
        gpu_ms += frame_gpu_ms;
        gpu_worst_ms = std::max(gpu_worst_ms, frame_gpu_ms);
        draws = frame_draws;
        vertices = frame_vertices;
        triangles = frame_triangles;
    }

    double average() const { return frames > 0 ? wall_ms / static_cast<double>(frames) : 0.0; }
    double gpu_average() const { return frames > 0 ? gpu_ms / static_cast<double>(frames) : 0.0; }
};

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
    ChunkPipeline pipeline;
    if (!pipeline.create(context, textures.descriptor_set_layout(), shader_dir)) {
        std::fprintf(stderr, "vulkan_v1: could not create the chunk pipeline (shaders in '%s'?)\n",
                     shader_dir);
        textures.destroy();
        context.destroy();
        return 4;
    }

    int code = 0;
    {
        // The device is scoped: it holds pipelines and buffers owned by the
        // objects above it, so it has to die before them, not at the end of run().
        VulkanRenderDevice device(context, pipeline, textures);
        // Before the region is uploaded, so the frames after it are the tiny ones.
        if (options.draw_tiny) {
            device.set_draw_tiny(true);
        }
        // Two shapes of run. The region mode is the original one: build a fixed
        // neighbourhood once, then draw it. The streaming mode hands the work to
        // the game's own world and mesh code and keeps the ring around the camera.
        std::unique_ptr<detail::StreamedWorld> streamed;
        detail::SceneBounds bounds;
        bool have_world = true;
        const int32_t stream_rd = options.columns > 0 ? options.columns : 4;
        if (options.stream) {
            streamed = std::make_unique<detail::StreamedWorld>();
            std::string why;
            if (!streamed->start(device, stream_rd, why)) {
                std::fprintf(stderr, "vulkan_v1: %s\n", why.c_str());
                have_world = false;
                code = 5;
            } else {
                std::printf("[v1] stream: render distance %d chunks, %d worker threads\n",
                            stream_rd, streamed->worker_count());
                std::fflush(stdout);
            }
        } else {
            bounds = detail::build_chunks(device, options.columns);
        }

        detail::Camera camera;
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
            detail::update_camera(window, camera, dt);
            if (options.fly) {
                // Straight along +X, only as far as this frame's own dt allows.
                camera.x += kFlyBlocksPerSecond * static_cast<float>(dt);
                ++flew_frames;
            }
            if (streamed) {
                // The game's own update, for this frame, at this camera position.
                streamed->tick(camera, dt);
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
            float view_projection[16];
            const float aspect = frame.extent.height > 0
                                     ? static_cast<float>(frame.extent.width) /
                                           static_cast<float>(frame.extent.height)
                                     : 1.0f;
            detail::view_projection(view_projection, camera, aspect);
            device.set_view_projection(view_projection);
            device.flush();
            if (!context.end_frame()) {
                glfwGetFramebufferSize(window, &width, &height);
                if (width > 0 && height > 0) {
                    context.resize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
                }
                continue;
            }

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
                second.add(frame.delta_ms, frame.gpu_ms, draws, vertices, triangles);
                total.add(frame.delta_ms, frame.gpu_ms, draws, vertices, triangles);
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
        if (streamed) {
            streamed->print_summary();
        }
        if (options.fly) {
            // Two counting bases, named: every loop iteration, and the frames `ran` measured.
            const double blocks = static_cast<double>(camera.x - flew_start_x);
            std::printf("[v1] flew %.1f blocks in %.2f s (%.1f blocks/s), %u frames flown, "
                        "%u measured, x -> %.1f\n",
                        blocks, blocks / kFlyBlocksPerSecond, kFlyBlocksPerSecond, flew_frames,
                        total.frames, static_cast<double>(camera.x));
            std::fflush(stdout);
        }
        print_stats("ran", total, bounds);
    }

    pipeline.destroy();
    textures.destroy();
    context.destroy();
    return code;
}

} // namespace vk1
