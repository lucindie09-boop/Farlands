#ifndef FARLANDS_UI_UI_SCALE_HPP
#define FARLANDS_UI_UI_SCALE_HPP

// -----------------------------------------------------------------------------
// One screen scale for every panel (the game's `ui_scale.tscn` / `ui_scale.cpp`).
//
// The game's rule is two steps: a chosen value is rounded to a whole number and
// kept between 1 and 4, and every panel asks that one node for its origin. V1's
// HUD did the same arithmetic inline in `vk_hud.cpp`: a base of height / 216 with
// a floor of 2, times half-integers for the General page's four choices. That is
// one rule written in two files and untestable in either.
//
// This header is the rule, engine-free and header-only: `choice_multiplier`
// turns the row's choice into V1's half-steps (choice 1 is the automatic size),
// `screen_scale` composes the window's height with it, and `chosen` is the
// game's own clamp for a value the UIScale node holds.
// -----------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace farlands {
namespace ui {
namespace ui_scale {

// The height the HUD was designed at: 3x on a 648-pixel-tall window.
inline constexpr float kReferenceHeight = 216.0f;
// The smallest scale the HUD draws at, so a short window is still readable.
inline constexpr float kMinScale = 2.0f;

// General > Gui Scale is a choice of 1x..4x on top of the automatic size. Choice 1
// is V1's own automatic size (1.0); 0 is half of it, and 3 is twice it.
[[nodiscard]] inline float choice_multiplier(int32_t choice) {
    if (choice < 0) return 1.0f;
    return static_cast<float>(choice + 1) * 0.5f;
}

// The HUD's scale for a window: its height against the design height, never below
// the floor, times the choice's multiplier.
[[nodiscard]] inline float screen_scale(float viewport_height, int32_t choice) {
    float scale = viewport_height / kReferenceHeight;
    if (scale < kMinScale) scale = kMinScale;
    return scale * choice_multiplier(choice);
}

// The game's UIScale: a value rounded to a whole number and clamped to 1..4.
[[nodiscard]] inline float chosen(float value) {
    return std::clamp(std::round(value), 1.0f, 4.0f);
}

} // namespace ui_scale
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_UI_SCALE_HPP
