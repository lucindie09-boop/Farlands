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

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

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
    const char* shader_dir = argc > 1 ? argv[1] : "bin/vk";

    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window, &width, &height);

    Context context;
    if (!context.create(window, static_cast<uint32_t>(width), static_cast<uint32_t>(height))) {
        std::fprintf(stderr, "vulkan_v1: no usable Vulkan device or swapchain\n");
        context.destroy();
        return 2;
    }
    glfwSetWindowUserPointer(window, &context);
    glfwSetFramebufferSizeCallback(window, on_framebuffer_resized);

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
        const detail::SceneBounds bounds = detail::build_chunks(device);

        detail::Camera camera;
        camera.x = bounds.centre_x;
        camera.z = bounds.centre_z + 40.0f;
        camera.y = bounds.surface_y + 20.0f;
        camera.pitch = -20.0f * detail::kDegreesToRadians;

        FrameTarget frame;
        // The camera's timestep comes from the wall clock, not from the device's
        // frame timer: on the first frame there is no previous one to measure.
        double last_time = glfwGetTime();
        double printed_ms = 0.0;
        int printed_frames = 0;
        while (!glfwWindowShouldClose(window)) {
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

            printed_ms += frame.delta_ms;
            ++printed_frames;
            if (printed_ms >= 1000.0) {
                const double per_frame = printed_ms / static_cast<double>(printed_frames);
                std::printf("[v1] %d frames in %.0f ms: %.2f ms/frame (%.0f fps), %d chunks, "
                            "%d surfaces\n",
                            printed_frames, printed_ms, per_frame,
                            per_frame > 0.0 ? 1000.0 / per_frame : 0.0, bounds.chunks,
                            bounds.surfaces);
                std::fflush(stdout);
                printed_ms = 0.0;
                printed_frames = 0;
            }
        }

        context.wait_idle();
    }

    pipeline.destroy();
    textures.destroy();
    context.destroy();
    return code;
}

} // namespace vk1
