// The screen's vignette and the inventory panel's drop shadow as bands of quads: see the header
// beside this file for why they are bands and `src/ui/inventory_effects.hpp` for the numbers.

#include "src/client/ui/vk_hud_inventory_effects.hpp"

#include "ui/inventory_effects.hpp"

#include <cmath>
#include <cstdint>

namespace vk1 {
namespace detail {

namespace {

namespace fx = farlands::ui::inventory_effects;

constexpr float kTau = 6.28318530718f;
constexpr float kHalfPi = 1.57079632679f;
constexpr float kPi = 3.14159265359f;
const uint8_t kNoBlack = 0;

// A band of a falloff: two contours of it, the inner one at `inner` alpha and the outer at
// `outer`, as one quad whose corners interpolate between them. The batch blends the two alphas
// across the band, so a band is a piece of the shader's ramp rather than a step in it.
void add_band(UiRenderer& ui, float ax, float ay, float bx, float by, float cx, float cy,
              float dx, float dy, uint8_t inner, uint8_t outer) {
    if (inner == kNoBlack && outer == kNoBlack) return;
    const float corners[4][2] = {{ax, ay}, {bx, by}, {cx, cy}, {dx, dy}};
    const UiColour colours[4] = {{0, 0, 0, inner}, {0, 0, 0, inner},
                                 {0, 0, 0, outer}, {0, 0, 0, outer}};
    ui.add_solid_quad_colours(corners, colours);
}

} // namespace

void add_screen_vignette(UiRenderer& ui, VkExtent2D extent) {
    if (extent.width == 0 || extent.height == 0) return;
    // The shader's `p = uv * 2 - 1` is an ellipse in pixels: radius 1 at the middle of every
    // edge, which is what the two half extents below are.
    const float rx = static_cast<float>(extent.width) * 0.5f;
    const float ry = static_cast<float>(extent.height) * 0.5f;
    // Sixteen bands with the alpha carried across each: the smoothstep's curve deviates from
    // those straight lines by less than a quarter of a level of 255, and the band ends are exact.
    constexpr int32_t kBands = 16;
    constexpr int32_t kSegments = 48;
    const float step = (fx::kVignetteEnd - fx::kVignetteStart) / static_cast<float>(kBands);
    // The last band runs from the end of the ramp out past the corners (1.4142 of a half
    // extent), where the shader's smoothstep has already reached 1 and its black is flat.
    for (int32_t band = 0; band <= kBands; ++band) {
        const float inner =
            band < kBands ? fx::kVignetteStart + step * static_cast<float>(band)
                          : fx::kVignetteEnd;
        const uint8_t inner_alpha = fx::alpha_byte(fx::vignette_at_radius(inner));
        const float outer = band < kBands ? inner + step : 1.5f;
        const uint8_t outer_alpha = fx::alpha_byte(fx::vignette_at_radius(outer));
        for (int32_t segment = 0; segment < kSegments; ++segment) {
            const float a0 = kTau * static_cast<float>(segment) / static_cast<float>(kSegments);
            const float a1 =
                kTau * static_cast<float>(segment + 1) / static_cast<float>(kSegments);
            const float c0 = std::cos(a0);
            const float s0 = std::sin(a0);
            const float c1 = std::cos(a1);
            const float s1 = std::sin(a1);
            add_band(ui, rx + rx * inner * c0, ry + ry * inner * s0, rx + rx * inner * c1,
                     ry + ry * inner * s1, rx + rx * outer * c1, ry + ry * outer * s1,
                     rx + rx * outer * c0, ry + ry * outer * s0, inner_alpha, outer_alpha);
        }
    }
}

void add_inventory_shadow(UiRenderer& ui, float panel_x, float panel_y, float panel_w,
                          float panel_h, float scale) {
    if (!(panel_w > 0.0f) || !(panel_h > 0.0f) || !(scale > 0.0f)) return;
    const float blur = fx::kShadowBlurUnits * scale;
    const float drop = fx::kShadowOffsetUnits * scale;
    if (!(blur > 0.0f)) return;
    // The box the shader measures from is the panel's own rect, dropped by the offset.
    const float cx = panel_x + panel_w * 0.5f;
    const float cy = panel_y + panel_h * 0.5f + drop;
    const float hw = panel_w * 0.5f;
    const float hh = panel_h * 0.5f;
    // Ten bands across a blur of 10 units: the straight line through a band is within half a
    // level of 255 of the shader's own curve at every scale.
    constexpr int32_t kBands = 10;
    // A contour at a distance from a box is that box grown by it, its corners rounded by it:
    // the Euclidean distance the shader takes, so a corner's halo is a quarter circle and not
    // a square carried out past it.
    constexpr int32_t kArcSteps = 8;
    constexpr int32_t kPoints = 4 * kArcSteps;
    const float corner_x[4] = {-hw, hw, hw, -hw};
    const float corner_y[4] = {-hh, -hh, hh, hh};
    const float corner_angle[4] = {kPi, kPi + kHalfPi, 0.0f, kHalfPi};

    const auto point_x = [&](int32_t k, float distance) {
        const int32_t corner = k / kArcSteps;
        const float angle =
            corner_angle[corner] + kHalfPi * static_cast<float>(k % kArcSteps) / kArcSteps;
        return cx + corner_x[corner] + distance * std::cos(angle);
    };
    const auto point_y = [&](int32_t k, float distance) {
        const int32_t corner = k / kArcSteps;
        const float angle =
            corner_angle[corner] + kHalfPi * static_cast<float>(k % kArcSteps) / kArcSteps;
        return cy + corner_y[corner] + distance * std::sin(angle);
    };

    for (int32_t band = 0; band < kBands; ++band) {
        const float inner = blur * static_cast<float>(band) / static_cast<float>(kBands);
        const float outer = blur * static_cast<float>(band + 1) / static_cast<float>(kBands);
        const uint8_t inner_alpha = fx::alpha_byte(fx::shadow_at_distance(inner, blur));
        const uint8_t outer_alpha = fx::alpha_byte(fx::shadow_at_distance(outer, blur));
        for (int32_t k = 0; k < kPoints; ++k) {
            const int32_t next = (k + 1) % kPoints;
            add_band(ui, point_x(k, inner), point_y(k, inner), point_x(next, inner),
                     point_y(next, inner), point_x(next, outer), point_y(next, outer),
                     point_x(k, outer), point_y(k, outer), inner_alpha, outer_alpha);
        }
    }
}

} // namespace detail
} // namespace vk1
