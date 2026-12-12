#ifndef FARLANDS_UI_UI_SCALE_HPP
#define FARLANDS_UI_UI_SCALE_HPP

// -----------------------------------------------------------------------------
// One screen scale for every panel, the game's (`godot_bindings/ui_scale.hpp`):
// a whole number of pixels per interface unit, whatever the window's size.
// "GUI Scale 2x" is two pixels a unit on a 648-pixel window and on a 1440 one.
//
// V1 used to derive its scale from the window's height (height / 216, floor 2, and a
// separate three-quarters-of-the-height rule for the inventory and the settings page), so a
// 999-pixel window drew the hotbar at 4.6x against the game's 2x. The game's rule is two
// steps: a chosen value is rounded to a whole number and kept inside the clamp, and a panel
// asks that one node for its origin, snapped to whole units. This header is both steps,
// engine-free and header-only, so V1 and its tests read the same arithmetic.
// -----------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace farlands {
namespace ui {
namespace ui_scale {

// The game's `UIScale::kDefault`, used until a choice is stored.
inline constexpr float kDefaultScale = 2.0f;
// The game's clamp on a stored value (`UIScale::kMin`, `kMax`).
inline constexpr float kMinScale = 1.0f;
inline constexpr float kMaxScale = 8.0f;

// General > GUI Scale is a choice index 0..3, meaning 1x..4x; -1 is no choice yet.
[[nodiscard]] inline float screen_scale(int32_t choice) {
    return choice < 0 ? kDefaultScale : static_cast<float>(std::min(choice, 3) + 1);
}

// The game's `UIScale::set_scale`: rounded to a whole number, then clamped.
[[nodiscard]] inline float chosen(float value) {
    return std::clamp(std::round(value), kMinScale, kMaxScale);
}

// The game's `UIScale::centered_origin`: the pixel offset that centres a `panel_units`-wide
// panel in a `viewport_px`-wide viewport, snapped to whole units. The naive
// `(viewport - panel_px) / 2` lands a panel on a half pixel whenever the viewport is odd,
// which shows as a seam and resampled art.
[[nodiscard]] inline float centered_origin(float viewport_px, float panel_units, float scale) {
    return std::floor((std::floor(viewport_px / scale) - panel_units) * 0.5f) * scale;
}

// The game's `UIScale::edge_origin`: a `panel_units`-wide row `inset_units` in from the far
// edge, on the same whole-unit grid. The hotbar uses inset 0, so its bottom edge sits on the
// screen's own.
[[nodiscard]] inline float edge_origin(float viewport_px, float panel_units, float inset_units,
                                       float scale) {
    return (std::floor(viewport_px / scale) - panel_units - inset_units) * scale;
}

} // namespace ui_scale
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_UI_SCALE_HPP
