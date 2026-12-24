#ifndef FARLANDS_UI_SHEEN_MATH_HPP
#define FARLANDS_UI_SHEEN_MATH_HPP

// -----------------------------------------------------------------------------
// The two soft marks a card and a settings section are made of: the sheen band that travels
// across a face, and the drop shadow behind a block of rows.
//
// The game's halves are `assets/shaders/ui_sheen.gdshader` (a wide, warped, mottled band
// sweeping along an axis at about 42 degrees) and `section_shadow.gdshader` (the inventory's
// drop shadow, measured in the section's own pixels inside a scrolling rect). Both are
// fragment shaders over a node's rect; V1 has no node tree, so the marks are quads pushed
// into the overlay (`src/client/ui/vk_overlay_marks.cpp`) and this header is what decides where
// they go and how strong they are.
//
// What V1's version does not carry: the game's band is two octaves of value noise on its
// edge and a third inside it, sampled per fragment. V1's band is one quad a frame with the
// warp carried as an offset, so a band is a straight-edged sheet with a soft edge rather
// than a mottled one -- the row says so, and at a card's size the difference is the shimmer
// inside the band, not its shape.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstdint>

namespace farlands {
namespace ui {
namespace sheen {

// The game's own numbers, in interface units: a period longer than a card's frame, so one
// card can never show two bands at once; a band a bit over a quarter of the period; 120
// units a second; a tilt of -0.9 (about 42 degrees); a warp of 36 units and grain of 7.
inline constexpr float kPeriod = 240.0f;
inline constexpr float kDuty = 0.28f;
inline constexpr float kTravel = 120.0f;
inline constexpr float kTilt = -0.90f;
inline constexpr float kWarp = 36.0f;
inline constexpr float kStrength = 0.26f;
// The two tones of a band, from the deep violet at its tail to the pale lilac at its head.
inline constexpr float kDeep[3] = {0.26f, 0.09f, 0.50f};
inline constexpr float kPale[3] = {0.55f, 0.33f, 0.86f};
// A band's edges are soft over this fraction of the period: the game's 0.04 rise and 0.13
// fall, kept as numbers so the quad's own alpha can fade them.
inline constexpr float kRise = 0.04f;
inline constexpr float kFall = 0.13f;
// The section shadow's own numbers: a 20 unit blur, a 4 unit drop, and the section's fill
// at 0.3375 of black -- the inventory shadow's alpha.
inline constexpr float kShadowBlur = 20.0f;
inline constexpr float kShadowOffset = 4.0f;
inline constexpr float kShadowAlpha = 0.3375f;

// The axis a band is measured along at a point: x per y of the sweep, so a tilt of -0.9 is a
// line leaning about 42 degrees.
[[nodiscard]] inline float axis(float local_x, float local_y, float tilt) {
    return local_x * tilt + local_y;
}

// `fract` that keeps a negative input positive: the game's shader runs this on a value that
// can be negative early in a card's cycle, and a C `fmod` would run the band backwards.
[[nodiscard]] inline float wrapped(float value) {
    const float f = value - std::floor(value);
    return f < 0.0f ? f + 1.0f : f;
}

// Where in its own period a surface is at `seconds`: 0 at the start, wrapping every period.
// `unit` is the GUI scale in pixels, so the band travels at the same speed at every scale.
[[nodiscard]] inline float phase_at(float seconds, float unit, float period) {
    if (!(period > 0.0f)) return 0.0f;
    return wrapped(-seconds * kTravel * unit / (period * unit));
}

// The band's body at a position along its axis: a soft rise over `kRise`, a plateau, and a
// soft fall over `kFall`. This is the sweep's own value before the mottling, which V1 does
// not carry.
[[nodiscard]] inline float band_body(float along, float duty) {
    const float d = duty <= 0.0f ? kDuty : duty;
    float rise = 0.0f;
    if (along > 0.0f) {
        rise = along < kRise ? along / kRise : 1.0f;
    }
    float fall = 1.0f;
    if (along > d) {
        fall = along >= d + kFall ? 0.0f : 1.0f - (along - d) / kFall;
    }
    // Smoothstep both ends: a straight ramp reads as a hard edge on a bright card.
    rise = rise * rise * (3.0f - 2.0f * rise);
    fall = fall * fall * (3.0f - 2.0f * fall);
    return rise * fall;
}

// One band's light at a point of a card `size_px` across, `seconds` into the run: the part of
// the sweep the point is in, warped by `warp_px` first. 0 outside the band, 1 at its middle.
[[nodiscard]] inline float band_at(float local_x, float local_y, float size_px, float seconds,
                                   float unit, float warp_px) {
    if (!(size_px > 0.0f) || !(unit > 0.0f)) return 0.0f;
    // The edge's warp is a triangle wave over the card's length: the same lean and narrow as
    // the game's noise, without the noise.
    const float travel = wrapped((axis(local_x, local_y, kTilt) + warp_px) / (kPeriod * unit) +
                                 phase_at(seconds, unit, kPeriod));
    return band_body(travel, kDuty);
}

// The band's own tone at a weight: the deep violet at the tail, the pale lilac at the head.
// The tone is what a quad is coloured with; the weight is what its alpha carries.
[[nodiscard]] inline void band_tone(float weight, float rgb[3]) {
    const float w = weight < 0.0f ? 0.0f : (weight > 1.0f ? 1.0f : weight);
    for (int32_t i = 0; i < 3; ++i) {
        rgb[i] = kDeep[i] + (kPale[i] - kDeep[i]) * w;
    }
}

// The band's contribution at a weight: its tone at `strength`, which is what the game's
// additive shader adds. A caller that blends with alpha uses `band_tone` and the weight.
[[nodiscard]] inline void band_colour(float weight, float rgb[3]) {
    const float w = weight < 0.0f ? 0.0f : (weight > 1.0f ? 1.0f : weight);
    band_tone(w, rgb);
    for (int32_t i = 0; i < 3; ++i) {
        rgb[i] *= w * kStrength;
    }
}

// A section's place inside its scrolling node: the game's `panel_rect` in the node's pixels,
// inset by the blur at every side and by the drop at the bottom. `rect` is (x, y, w, h) of
// the section, `grown` is the node's own rect the same way.
struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

[[nodiscard]] inline Rect shadow_panel(const Rect& section, float blur, float offset) {
    return Rect{section.x - blur, section.y - blur, section.w + 2.0f * blur,
                section.h + 2.0f * blur + offset};
}

// The rounded box's distance at a pixel, in the shadow's own units: negative inside the
// panel, positive outside, and following the corner radius rather than only at the tip.
[[nodiscard]] inline float box_distance(float px, float py, const Rect& panel, float corner) {
    const float cx = panel.x + panel.w * 0.5f;
    const float cy = panel.y + panel.h * 0.5f + kShadowOffset;
    const float hx = panel.w * 0.5f - (corner > 0.0f ? corner : 0.0f);
    const float hy = panel.h * 0.5f - (corner > 0.0f ? corner : 0.0f);
    const float qx = std::fabs(px - cx) - (hx > 0.0f ? hx : 0.0f);
    const float qy = std::fabs(py - cy) - (hy > 0.0f ? hy : 0.0f);
    const float outside = std::sqrt((qx > 0.0f ? qx * qx : 0.0f) + (qy > 0.0f ? qy * qy : 0.0f));
    const float inside = (qx > qy ? qx : qy) < 0.0f ? (qx > qy ? qx : qy) : 0.0f;
    return outside + inside - (corner > 0.0f ? corner : 0.0f);
}

// The shadow's alpha at a pixel: the fill's own alpha inside the panel, fading to nothing at
// `blur` outside it. The section's interior is on screen, so this is the plate the rows
// stand on and not an outline.
[[nodiscard]] inline float shadow_at(float px, float py, const Rect& panel, float blur,
                                     float alpha) {
    const float distance = box_distance(px, py, panel, 0.0f);
    if (!(blur > 0.0f)) return distance <= 0.0f ? alpha : 0.0f;
    if (distance <= 0.0f) return alpha;
    if (distance >= blur) return 0.0f;
    const float t = 1.0f - distance / blur;
    return alpha * t * t * (3.0f - 2.0f * t);
}

}  // namespace sheen
}  // namespace ui
}  // namespace farlands

#endif  // FARLANDS_UI_SHEEN_MATH_HPP
