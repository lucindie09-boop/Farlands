#include "src/client/render/vk_far_hole_pass.hpp"

#include "src/client/render/vk_scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

// The far-hole fill: see the header for why it is one quad and not a pass of its own.

namespace vk1 {
namespace detail {

namespace {

// The run's answer, set once from the command line. A function-local read is enough: the frame
// loop asks the same question every frame and the answer never changes inside a run.
bool g_far_hole_enabled = false;

// How far along the horizon the quad stands, as a share of the far plane. Depth in the projection
// is the distance along the view axis, and a corner of this quad is no further along it than the
// middle, so 0.9 keeps every fragment inside the far plane even with the camera tilted.
constexpr double kFillDepthShare = 0.9;

// The widest angle below the horizon the quad reaches. The frame's bottom edge is `half the field
// of view` below the horizon when the camera is level, so 45 degrees clears the frame at every
// pitch a player holds; a camera pointed steeply down is looking at ground a few blocks away, which
// the terrain itself covers.
constexpr double kFillMaxDropDegrees = 45.0;

// A margin on the width, so the quad crosses the frustum rather than meeting its edge exactly.
constexpr double kFillWidthMargin = 1.02;

// -----------------------------------------------------------------------------
// The fill's colour is a fogged horizon tone in the overlay's own space.
//
// The fill does not go through the scene shader: it is a flat triangle in the overlay's batch,
// and `overlay.frag` treats its input as a SCREEN colour -- it DECODES it to linear, and the
// sRGB view then encodes it again, so the byte it was handed is the byte that lands. The colour
// below is therefore derived the way the scene pass derives its own: a linear fog tone run
// through the ACES curve, then encoded to the sRGB byte the overlay is handed.
//
// Matched exactly: the ACES curve and the sRGB encode, so the fill sits in the same tone
// space as the fogged terrain at the frame's edge.
// -----------------------------------------------------------------------------

// The horizon fog tone, linear. A constant rather than the frame's fog: the band it fills is
// beyond every distance the frame's fog was tuned for, so it reads as the far haze itself.
constexpr float kHorizonFog[3] = {0.70f, 0.80f, 0.95f};

// The ACES curve `environment.glslinc` tones the fog with, per channel.
float aces_tonemap_channel(float x) {
    const float a = 2.51f;
    const float b = 0.03f;
    const float c = 2.43f;
    const float d = 0.59f;
    const float e = 0.14f;
    return std::clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0f, 1.0f);
}

// Linear to an 8-bit sRGB target's value: the same curve the scene view encodes with, written out
// because this file works in bytes rather than through a framebuffer.
float encode_srgb_channel(float linear) {
    return linear <= 0.0031308f ? 12.92f * linear
                                : 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f;
}

// One line a run: the derived colour, and the frame's fog colour beside it, because the two part
// company at any hour that is not noon and the line is how a run says so.
bool g_colour_reported = false;

} // namespace

void far_hole_fill_colour(float out_rgb[3]) {
    for (int32_t i = 0; i < 3; ++i) {
        out_rgb[i] = encode_srgb_channel(aces_tonemap_channel(kHorizonFog[i]));
    }
}

void set_far_hole_enabled(bool on) { g_far_hole_enabled = on; }

bool far_hole_enabled() { return g_far_hole_enabled; }

int32_t far_hole_rows(VkExtent2D extent, const Camera& camera) {
    const double half_fov = static_cast<double>(kFieldOfViewDegrees) * kDegreesToRadians * 0.5;
    const double half_tan = std::tan(half_fov);
    if (!(half_tan > 1.0e-6) || extent.height == 0) {
        return 0;
    }
    // A point on the horizon is straight along the view axis at eye height, so it sits `tan(pitch)`
    // above the centre of the frame. Vulkan's clip space has y down, so the horizon's uv row is
    // 0.5 - 0.5 * tan(pitch) / tan(half the field of view): looking down raises it on the screen.
    const double uv_y = 0.5 - 0.5 * std::tan(static_cast<double>(camera.pitch)) / half_tan;
    const double row = (1.0 - uv_y) * static_cast<double>(extent.height);
    const double height = static_cast<double>(extent.height);
    const int32_t horizon = static_cast<int32_t>(std::clamp(row, 0.0, height));
    return static_cast<int32_t>(extent.height) - horizon;
}

bool add_far_hole_fill(Overlay& overlay, const Camera& camera, VkExtent2D extent,
                       const float fog_rgb[3]) {
    const double far_plane = static_cast<double>(camera.far_plane);
    if (!(far_plane > 1.0) || extent.width == 0 || extent.height == 0) {
        return false;
    }
    float forward[3];
    float right[3];
    float up[3];
    camera_basis(camera, forward, right, up);
    // The quad lies along the horizon, so only the look's horizontal part places it: looking
    // straight up or straight down leaves that part at zero and there is no fill to draw.
    const double flat = std::hypot(static_cast<double>(forward[0]), static_cast<double>(forward[2]));
    if (!(flat > 0.1)) {
        return false;
    }
    const double ahead_x = static_cast<double>(forward[0]) / flat;
    const double ahead_z = static_cast<double>(forward[2]) / flat;
    // `right` is already horizontal and unit length (src/client/render/vk_camera.cpp).
    const double right_x = static_cast<double>(right[0]);
    const double right_z = static_cast<double>(right[2]);

    const double half_fov = static_cast<double>(kFieldOfViewDegrees) * kDegreesToRadians * 0.5;
    const double distance = far_plane * kFillDepthShare;
    const double aspect = static_cast<double>(extent.width) / static_cast<double>(extent.height);
    const double half_width = distance * std::tan(half_fov) * aspect * kFillWidthMargin;
    // The frame's bottom edge sits `half the field of view` below the horizon when the camera is
    // level, and less of it as the camera tilts up. The quad reaches that far, never past the
    // angle above which its own plane would pass behind the eye.
    const double below_horizon =
        std::clamp(half_fov - static_cast<double>(camera.pitch), 0.05,
                   kFillMaxDropDegrees * kDegreesToRadians);
    const double drop = distance * std::tan(below_horizon);

    const double centre_x = static_cast<double>(camera.x) + ahead_x * distance;
    const double centre_z = static_cast<double>(camera.z) + ahead_z * distance;
    const float top = camera.y;
    const float bottom = static_cast<float>(static_cast<double>(camera.y) - drop);

    const farlands::Vec3 top_left{static_cast<float>(centre_x - right_x * half_width), top,
                                  static_cast<float>(centre_z - right_z * half_width)};
    const farlands::Vec3 top_right{static_cast<float>(centre_x + right_x * half_width), top,
                                   static_cast<float>(centre_z + right_z * half_width)};
    const farlands::Vec3 bottom_right{static_cast<float>(centre_x + right_x * half_width), bottom,
                                      static_cast<float>(centre_z + right_z * half_width)};
    const farlands::Vec3 bottom_left{static_cast<float>(centre_x - right_x * half_width), bottom,
                                     static_cast<float>(centre_z - right_z * half_width)};

    // The horizon fog colour, not the frame's raw one: see the block above for the two spaces
    // this crosses. `fog_rgb` is the caller's own frame fog, kept in the signature and reported
    // beside the result -- a run whose hour has moved the frame's fog away from the constant is
    // a run where the fill and the terrain's own fog disagree.
    float colour[3];
    far_hole_fill_colour(colour);
    if (!g_colour_reported) {
        g_colour_reported = true;
        std::printf("[v1] far hole colour: horizon fog %.2f %.2f %.2f -> screen %.2f %.2f %.2f "
                    "(ACES tonemap, sRGB encode); frame fog %.2f %.2f %.2f\n",
                    static_cast<double>(kHorizonFog[0]), static_cast<double>(kHorizonFog[1]),
                    static_cast<double>(kHorizonFog[2]), static_cast<double>(colour[0]),
                    static_cast<double>(colour[1]), static_cast<double>(colour[2]),
                    static_cast<double>(fog_rgb[0]), static_cast<double>(fog_rgb[1]),
                    static_cast<double>(fog_rgb[2]));
        std::fflush(stdout);
    }

    // The overlay does not cull, so the winding only has to be consistent with the rest of its
    // triangles rather than clockwise: two triangles, drawn as the quad's four corners in order.
    overlay.add_triangle(top_left, top_right, bottom_right, colour);
    overlay.add_triangle(top_left, bottom_right, bottom_left, colour);
    return true;
}

} // namespace detail
} // namespace vk1
