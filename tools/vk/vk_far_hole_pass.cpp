#include "tools/vk/vk_far_hole_pass.hpp"

#include "tools/vk/vk_scene.hpp"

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
// The fill's colour is the far tier's own, in the far tier's own space.
//
// `lod.frag` ends a tile with `mix(lit, aces_tonemap(FOG_COLOR), fade)` and writes that into the
// scene pass's sRGB view, so a tile at the end of the band lands on the byte
// `srgb_encode(aces_tonemap(FOG_COLOR))` -- a LINEAR value put through the tonemap, then encoded by
// the view on write.
//
// The fill does not go through that shader: it is a flat triangle in the overlay's batch, and
// `overlay.frag` treats its input as a SCREEN colour -- it DECODES it to linear, and the sRGB view
// then encodes it again, so the byte it was handed is the byte that lands. Handing it the frame's
// raw fog colour therefore did two things the tiles do not do: it skipped the ACES tonemap and it
// never encoded, which is why the band read darker and much bluer than the tiles beside it --
// 0.70 0.80 0.95 is luma 0.79 where the tiles' own fog end is 0.88.
//
// So the fill now runs the far tier's two steps itself and hands the overlay the RESULT. Both
// numbers below are `lod.frag`'s and `environment.glslinc`'s, in the order that shader applies
// them.
//
// Matched exactly: the fog constant, the ACES curve and the sRGB encode, so a fragment of the fill
// and a fragment of a fully fogged tile write the same byte.
// Approximated: the tile's LIT RESIDUE. A tile is only fully fogged at the far plane, and the band
// it draws stops short of that, so the tiles nearest the hole keep a little of their own albedo
// (`1 - fade` of it) that one flat colour cannot follow -- it is whichever block is under that
// piece of ground. `vk_lod_presenter.cpp` sets the far band's fog end to the camera's far plane
// (`fog_end_blocks = camera_.far_plane`), so at the fill's own depth the residue is
// `(1 - 0.9) / (1 - begin/far)` of the albedo, which for the shipped begin of 512 blocks is a
// tenth or less -- and the hole is at the END of the band, where it is smaller still. A colour
// that followed it would need the far grid's own outer radius and the ground's average albedo,
// neither of which this file is given.
// -----------------------------------------------------------------------------

// `lod.frag`'s `FOG_COLOR`: the far tier's fog base, a constant in that shader rather than the
// frame's fog, because it is the only fog range that can be right kilometres out.
constexpr float kFarTierFog[3] = {0.70f, 0.80f, 0.95f};

// The ACES curve `environment.glslinc` (and `lod.frag`) tone the fog with, per channel.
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
        out_rgb[i] = encode_srgb_channel(aces_tonemap_channel(kFarTierFog[i]));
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
    // `right` is already horizontal and unit length (tools/vk/vk_camera.cpp).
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

    // The far tier's fogged colour, not the frame's raw one: see the block above for the two spaces
    // this crosses. `fog_rgb` is the caller's own frame fog, kept in the signature and reported
    // beside the result -- a run whose hour has moved the frame's fog away from the far tier's
    // constant is a run where those two surfaces, and not just this pair of numbers, disagree.
    float colour[3];
    far_hole_fill_colour(colour);
    if (!g_colour_reported) {
        g_colour_reported = true;
        std::printf("[v1] far hole colour: far tier fog %.2f %.2f %.2f -> screen %.2f %.2f %.2f "
                    "(ACES tonemap, sRGB encode); frame fog %.2f %.2f %.2f\n",
                    static_cast<double>(kFarTierFog[0]), static_cast<double>(kFarTierFog[1]),
                    static_cast<double>(kFarTierFog[2]), static_cast<double>(colour[0]),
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
