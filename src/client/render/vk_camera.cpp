// The V1 camera: the basis, the projection and the keyboard input.
//
// Split out of vk_scene.cpp when that file reached the line cap, and along the
// responsibility the split should follow: the driver owns the window, the frame loop
// and the options, while this file owns where the camera is and how it is turned
// into a matrix. Nothing here knows about frames or Vulkan beyond the seam's keys.

#include "src/client/render/vk_scene.hpp"

#include "core/block_types.hpp"
#include "core/look.hpp"
#include "render/camera_jitter.hpp"
#include "src/client/render/vk_post.hpp"
#include "src/client/player/vk_actions.hpp"
#include "src/client/platform/vk_window.hpp"
#include "world/block_editor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

Vec3 cross(Vec3 a, Vec3 b) {
    return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// The game's third-person numbers (`player_controller_internal.hpp`): four blocks back,
// sampled every quarter block and never closer than a quarter block to the eye.
constexpr float kThirdPersonOffset = 4.0f;
constexpr float kCameraStep = 0.25f;
constexpr float kCameraMinDist = 0.25f;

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

// The camera's basis before the hit's lean: forward from yaw and pitch, right
// horizontal, up from the two. Yaw 0 looks down -Z. A front view (the game's third
// view 2) turns the drawn basis round and flips the pitch, matching `from_euler(-pitch,
// pi)` on the node.
void camera_axes_raw(const Camera& camera, Vec3& forward, Vec3& right, Vec3& up) {
    const float yaw = camera.view_flipped ? camera.yaw + 3.14159265358979323846f
                                          : camera.yaw;
    const float pitch = camera.view_flipped ? -camera.pitch : camera.pitch;
    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);
    const float cp = std::cos(pitch);
    const float sp = std::sin(pitch);
    forward = Vec3{sy * cp, sp, -cy * cp};
    // cross(forward, world up) with the pitch taken out of it: the same direction, already unit
    // length, and it does not collapse at the pole, which is what lets the pitch reach the game's
    // own 90 degrees (`core/look.hpp`). The forward vector's own form went to zero there.
    right = Vec3{cy, 0.0f, sy};
    up = cross(right, forward);
}

// The drawn basis: the raw one with the hit's lean turned into it. The lean is a
// camera-frame rotation (`Camera::lean`, columns), so it is applied on the right: what
// it does to the frame's three axes is what it does to the view.
void camera_axes(const Camera& camera, Vec3& forward, Vec3& right, Vec3& up) {
    camera_axes_raw(camera, forward, right, up);
    const float* m = camera.lean;
    const bool identity = m[0] == 1.0f && m[1] == 0.0f && m[2] == 0.0f &&
                          m[3] == 0.0f && m[4] == 1.0f && m[5] == 0.0f &&
                          m[6] == 0.0f && m[7] == 0.0f && m[8] == 1.0f;
    if (identity) return;
    const Vec3 back{-forward.x, -forward.y, -forward.z};
    const auto turn = [&](int column) {
        return Vec3{right.x * m[column] + up.x * m[column + 1] + back.x * m[column + 2],
                    right.y * m[column] + up.y * m[column + 1] + back.y * m[column + 2],
                    right.z * m[column] + up.z * m[column + 1] + back.z * m[column + 2]};
    };
    right = turn(0);
    up = turn(3);
    const Vec3 new_back = turn(6);
    forward = Vec3{-new_back.x, -new_back.y, -new_back.z};
}

} // namespace

void print_flight_summary(const Camera& camera, float start_x, uint32_t frames_flown,
                          uint32_t measured_frames, float blocks_per_second) {
    const double blocks = static_cast<double>(camera.x - start_x);
    std::printf("[v1] flew %.1f blocks in %.2f s (%.1f blocks/s), %u frames flown, "
                "%u measured, x -> %.1f\n",
                blocks, blocks / blocks_per_second, static_cast<double>(blocks_per_second),
                frames_flown, measured_frames, static_cast<double>(camera.x));
    std::fflush(stdout);
}

void apply_camera_jitter(Camera& camera, const std::vector<std::string>& effects, float strength,
                         float rate, double seconds) {
    camera.jitter_x = 0.0f;
    camera.jitter_y = 0.0f;
    if (std::find(effects.begin(), effects.end(), "camera_jitter") == effects.end() ||
        strength <= 0.0f) {
        return;
    }
    // The Shaders page's two rows: 0.02 m at 24 shakes a second are the registry's defaults.
    float offset[2] = {0.0f, 0.0f};
    farlands::render::camera_jitter_offset(seconds, static_cast<double>(strength),
                                           static_cast<double>(rate), offset);
    camera.jitter_x = offset[0];
    camera.jitter_y = offset[1];
    if (!camera.jitter_announced) {
        camera.jitter_announced = true;
        std::printf("[v1] camera jitter: %.3f m at %.0f Hz, offset %.3f,%.3f m\n",
                    static_cast<double>(strength), static_cast<double>(rate),
                    static_cast<double>(camera.jitter_x),
                    static_cast<double>(camera.jitter_y));
        std::fflush(stdout);
    }
}

void apply_camera_jitter(Camera& camera, const PostChain& post, double seconds) {
    apply_camera_jitter(camera, post.effect_ids(), post.camera_jitter_strength(),
                        post.camera_jitter_rate(), seconds);
}

void camera_basis(const Camera& camera, float forward[3], float right[3], float up[3]) {
    Vec3 f;
    Vec3 r;
    Vec3 u;
    camera_axes(camera, f, r, u);
    forward[0] = f.x;
    forward[1] = f.y;
    forward[2] = f.z;
    right[0] = r.x;
    right[1] = r.y;
    right[2] = r.z;
    up[0] = u.x;
    up[1] = u.y;
    up[2] = u.z;
}

void camera_forward(const Camera& camera, float out[3]) {
    // The aim's ray, never the drawn basis: a hit's lean and the front view's flip are
    // cosmetic, and a crosshair that moved with them would mark another block.
    Vec3 forward;
    Vec3 right;
    Vec3 up;
    camera_axes_raw(camera, forward, right, up);
    out[0] = forward.x;
    out[1] = forward.y;
    out[2] = forward.z;
}

void view_projection(float out[16], const Camera& camera, float aspect) {
    // Vulkan's clip space differs from OpenGL's in two ways that both bite: Y
    // points DOWN (so the projection's Y term is negated) and depth runs 0..1
    // rather than -1..1 (so the depth row is the 0..1 one). Getting either wrong
    // gives an upside-down picture or a blank one, so both are written out here
    // instead of being copied from a GL tutorial.
    const float fov_y = kFieldOfViewDegrees * kDegreesToRadians;
    const float near_plane = 0.1f;
    // The plane is the camera's, not a constant: the far field raises it through its
    // presenter so its horizon is inside the frustum, and puts the driver's own value
    // back when the mode is off (see Camera::far_plane).
    const float far_plane = camera.far_plane;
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
    // The camera effect's offset is in the camera's own right and up: the eye moves, the
    // basis does not, so the picture shakes without the view turning.
    const Vec3 eye{camera.x + right.x * camera.jitter_x + up.x * camera.jitter_y,
                   camera.y + right.y * camera.jitter_x + up.y * camera.jitter_y,
                   camera.z + right.z * camera.jitter_x + up.z * camera.jitter_y};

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

namespace {

// How far back the camera can sit before the sample enters a cell that is not air. The
// game walks the same quarter-block samples against its collision resolver; the editor's
// block query is the stand-in here, so a non-air cell is what pulls the camera in.
float camera_clear_distance(const VoxelEngine::BlockEditor& editor, const Vec3& eye,
                            const Vec3& direction, float max_distance) {
    float t = kCameraMinDist;
    while (t < max_distance) {
        const Vec3 p{eye.x + direction.x * t, eye.y + direction.y * t, eye.z + direction.z * t};
        const int32_t x = static_cast<int32_t>(std::floor(p.x));
        const int32_t y = static_cast<int32_t>(std::floor(p.y));
        const int32_t z = static_cast<int32_t>(std::floor(p.z));
        if (editor.query_block(x, y, z) != VoxelEngine::BlockIDs::AIR) {
            return std::max(t - kCameraStep, kCameraMinDist);
        }
        t += kCameraStep;
    }
    return max_distance;
}

} // namespace

void cycle_third_person(Camera& camera) {
    camera.third_person_view = (camera.third_person_view + 1) % 3;
}

void apply_third_person(Camera& camera, const VoxelEngine::BlockEditor* editor) {
    if (camera.third_person_view == 0) {
        camera.view_flipped = false;
        return;
    }
    Vec3 forward;
    Vec3 right;
    Vec3 up;
    // Raw axes: this is the eye's look ray, before the front view turns the drawn basis
    // around and before a hit leans it.
    camera_axes_raw(camera, forward, right, up);
    (void)right;
    (void)up;
    const Vec3 eye{camera.x, camera.y, camera.z};
    // View 1 sits behind the eye looking forward; view 2 sits in front looking back.
    const bool front = camera.third_person_view == 2;
    const Vec3 away = front ? forward
                            : Vec3{-forward.x, -forward.y, -forward.z};
    const float distance = editor != nullptr
                               ? camera_clear_distance(*editor, eye, away, kThirdPersonOffset)
                               : kThirdPersonOffset;
    camera.x = eye.x + away.x * distance;
    camera.y = eye.y + away.y * distance;
    camera.z = eye.z + away.z * distance;
    camera.view_flipped = front;
}

void update_look(Window* window, Camera& camera, double dt) {
    const auto held = [window](Key key) { return window != nullptr && window->key_down(key); };
    // The arrow keys: the default way to look, and the only one a run without `--player`
    // has. Shared by the fly camera and the player body, because where you look is not a
    // physics question and the two modes should not answer it differently.
    const float look = static_cast<float>(dt) * 1.5f;
    if (held(Key::kLeft)) camera.yaw -= look;
    if (held(Key::kRight)) camera.yaw += look;
    if (held(Key::kUp)) camera.pitch += look;
    if (held(Key::kDown)) camera.pitch -= look;
    // The clamp every frame: 89 degrees for this input, which is what `--cam` lands on and what
    // the cull sweep measures. It widens to the look rule's 90 (core/look.hpp) only while the
    // cursor is captured, where the aim is the player's and the game's own limit is the one that
    // applies. A run that never captures -- `--shot`, `--cam`, the sweep, any run without
    // `--player` -- reaches the same 89 it always did.
    const float limit = (window != nullptr && window->cursor_captured())
                            ? farlands::look::kMaxPitch
                            : 89.0f * kDegreesToRadians;
    camera.pitch = std::clamp(camera.pitch, -limit, limit);
}

void look_from_delta(Camera& camera, double dx, double dy, float sensitivity) {
    farlands::look::apply_look(camera.yaw, camera.pitch, dx, dy, sensitivity);
}

void update_camera(Window* window, const ActionMap& actions, Camera& camera, double dt,
                   bool ui_open) {
    // The fly camera is the game's `fly_mode_` step (`player_controller_input.cpp:57-79`):
    // the four directions plus world-Y jump/sneak as ONE wish vector, normalised so a
    // diagonal is not faster, times `fly_speed` -- no sprint term, which the game does not
    // apply in flight either. A rebound key moves the camera and the body together, because
    // it is one map.
    Vec3 forward;
    Vec3 right;
    Vec3 up;
    camera_axes(camera, forward, right, up);
    Vec3 wish{0.0f, 0.0f, 0.0f};
    // A screen owns the input (`player_controller_input.cpp:62-63`): the fly wish stays at
    // zero while one is up, the same suppression the walking body's `PlayerInput` gets.
    const auto move = [&](Action action) { return !ui_open && actions.down(action); };
    if (move(Action::kMoveForward)) {
        wish.x += forward.x;
        wish.y += forward.y;
        wish.z += forward.z;
    }
    if (move(Action::kMoveBack)) {
        wish.x -= forward.x;
        wish.y -= forward.y;
        wish.z -= forward.z;
    }
    if (move(Action::kMoveRight)) {
        wish.x += right.x;
        wish.z += right.z;
    }
    if (move(Action::kMoveLeft)) {
        wish.x -= right.x;
        wish.z -= right.z;
    }
    if (move(Action::kJump)) wish.y += 1.0f;
    if (move(Action::kSneak)) wish.y -= 1.0f;
    const float length = std::sqrt(wish.x * wish.x + wish.y * wish.y + wish.z * wish.z);
    if (length > 0.0f) {
        const float step = camera.fly_speed * static_cast<float>(dt) / length;
        camera.x += wish.x * step;
        camera.y += wish.y * step;
        camera.z += wish.z * step;
    }

    update_look(window, camera, dt);
}

} // namespace detail

} // namespace vk1
