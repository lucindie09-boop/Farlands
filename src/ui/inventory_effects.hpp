#ifndef FARLANDS_UI_INVENTORY_EFFECTS_HPP
#define FARLANDS_UI_INVENTORY_EFFECTS_HPP

// -----------------------------------------------------------------------------
// The three marks the inventory screen lays over the world, in the order the game draws them:
// the scrim, the edge vignette and the panel's drop shadow.
//
// The game's halves are two of its shaders and one node:
//   * `inventory_vignette.gdshader`: black over the outer band, `smoothstep(0.62, 1.05, r)`
//     of the frame's own `uv * 2 - 1`, at 0.30 of alpha;
//   * `inventory_shadow.gdshader`: the panel's box dropped by 2 units, black at 0.3375 falling
//     to nothing over a 10-unit blur, measured by the Euclidean distance to that box so the
//     corners round off;
//   * `InventoryDim`, a full-frame ColorRect in black at 0.35.
// The inventory node's three overlay children are inserted just before it, so the stack runs
// scrim, vignette, shadow, panel, and the HUD the node comes after -- the hotbar, the bars, the
// chat -- is under all three.
//
// The settings page's backdrop is the same treatment: `SettingsMenu::_ready` adds the same 35%
// scrim and its own vignette node at the same two numbers (`kPanelVignetteStart`,
// `kPanelVignetteAlpha`), both under every page. What it drops over the scrim is the shadow rule
// again, once per section and with the fill left on (`section_shadow.gdshader`: alpha 0.3375, a
// 10-unit blur, a 2-unit drop, a 6-unit corner, and the rows stand on the plate).
//
// V1 has no shaders on the HUD's batch, so `src/client/ui/vk_hud_inventory_effects.cpp` tessellates
// these two falloffs into rings: the alpha here is what each ring is coloured with, and this
// header is what a test or a demo can hold without a frame.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstdint>

namespace farlands {
namespace ui {
namespace inventory_effects {

// The game's own numbers, in interface units (the two lengths) and in alpha.
inline constexpr float kDimAlpha = 0.35f;
inline constexpr float kVignetteStart = 0.62f;
inline constexpr float kVignetteEnd = 1.05f;
inline constexpr float kVignetteAlpha = 0.30f;
inline constexpr float kShadowBlurUnits = 10.0f;
inline constexpr float kShadowOffsetUnits = 2.0f;
inline constexpr float kShadowAlpha = 0.3375f;

// The shader's own `smoothstep`, with a flat edge rather than a division by zero when the two
// edges are equal or reversed.
[[nodiscard]] inline float smoothstep(float edge0, float edge1, float x) {
    if (!(edge1 > edge0)) {
        return x < edge0 ? 0.0f : 1.0f;
    }
    const float t = x < edge0 ? 0.0f : (x > edge1 ? 1.0f : (x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

// The vignette's black at a distance from the frame's centre, in the shader's own space: 0 at
// the centre, 1 at the middle of each edge, about 1.41 in the corners.
[[nodiscard]] inline float vignette_at_radius(float radius) {
    return smoothstep(kVignetteStart, kVignetteEnd, radius) * kVignetteAlpha;
}

// The same at a frame point, u and v in 0..1 from the top left.
[[nodiscard]] inline float vignette_at(float u, float v) {
    const float px = u * 2.0f - 1.0f;
    const float py = v * 2.0f - 1.0f;
    return vignette_at_radius(std::sqrt(px * px + py * py));
}

// The shadow's black at a distance outside the dropped box: `alpha` at the edge, nothing at
// `blur`. `alpha` is the panel's 0.3375 for both readers -- the pack's shadow and a settings
// section's plate -- and is a parameter so the rule is one function and not two copies.
[[nodiscard]] inline float shadow_at_distance(float distance, float blur,
                                             float alpha = kShadowAlpha) {
    if (!(blur > 0.0f)) {
        return distance > 0.0f ? 0.0f : alpha;
    }
    return alpha * (1.0f - smoothstep(0.0f, blur, distance));
}

// The shadow's black at a pixel. `panel_*` is the panel's rect in pixels; `offset_px` drops it
// and `blur_px` is the falloff's own length, both the units above times the screen's scale.
[[nodiscard]] inline float shadow_at(float px, float py, float panel_x, float panel_y,
                                     float panel_w, float panel_h, float offset_px,
                                     float blur_px) {
    const float cx = panel_x + panel_w * 0.5f;
    const float cy = panel_y + panel_h * 0.5f + offset_px;
    const float dx = std::fabs(px - cx) - panel_w * 0.5f;
    const float dy = std::fabs(py - cy) - panel_h * 0.5f;
    const float ox = dx > 0.0f ? dx : 0.0f;
    const float oy = dy > 0.0f ? dy : 0.0f;
    return shadow_at_distance(std::sqrt(ox * ox + oy * oy), blur_px);
}

// An alpha as the batch's byte: rounded rather than truncated, so a half step lands where the
// shader would.
[[nodiscard]] inline uint8_t alpha_byte(float alpha) {
    const float a = alpha < 0.0f ? 0.0f : (alpha > 1.0f ? 1.0f : alpha);
    return static_cast<uint8_t>(std::lround(static_cast<double>(a) * 255.0));
}

}  // namespace inventory_effects
}  // namespace ui
}  // namespace farlands

#endif  // FARLANDS_UI_INVENTORY_EFFECTS_HPP
