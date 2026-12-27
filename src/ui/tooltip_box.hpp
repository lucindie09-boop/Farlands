#ifndef FARLANDS_UI_TOOLTIP_BOX_HPP
#define FARLANDS_UI_TOOLTIP_BOX_HPP

// -----------------------------------------------------------------------------
// A tooltip's box and where it goes, without a window.
//
// The client's layer (`src/client/app/vk_hud_overlay.cpp`) measures the hovered item's own
// tooltip text, puts the box 14 pixels to the right of the pointer with its BOTTOM edge
// level with the pointer, and then pulls it back inside the screen so a tooltip in the
// corner is not a tooltip half off it. The box is 90% solid, so what is under it still
// reads faintly through.
//
// The text is in GUI units, the same units the settings panel's labels use: one unit is one
// art texel of the font at the tooltip's size. A line is 8 units tall (16 px at scale 2) and
// the box keeps 3 units of padding on each side.
//
// Engine-free, so the placement can be pinned by a test rather than by a screenshot.
// -----------------------------------------------------------------------------

#include <algorithm>
#include <cstdint>

namespace farlands::ui::tooltip {

inline constexpr double kFontUnits = 7.0;
inline constexpr double kLineUnits = 8.0;
// The game's `kTooltipPad` (4 units), which the stylebox and the drawing both use, so the model
// of the box agrees with the pixels the client draws (`src/client/ui/vk_ui_atlas.cpp`).
inline constexpr double kPaddingUnits = 4.0;
// 14 units to the right of the pointer, and its bottom edge level with it: the game's own
// two numbers, which its probes hold.
inline constexpr double kOffsetX = 14.0;
inline constexpr double kOffsetY = 0.0;
inline constexpr double kAlpha = 0.9;
// The text carries a 1 px shadow either side of the glyphs.
inline constexpr double kTextSlack = 2.0;

struct Box {
    double x = 0.0;
    double y = 0.0;
    double w = 0.0;
    double h = 0.0;
    double alpha = kAlpha;
};

// The box a `lines`-line tooltip needs, with `text_units` the widest line in GUI units. Both
// grow with the caller's scale, which is the interface scale.
[[nodiscard]] inline Box size_of(int32_t lines, double text_units, double scale) {
    Box box;
    if (lines < 1) lines = 1;
    box.w = (text_units + kPaddingUnits * 2.0) * scale;
    box.h = (static_cast<double>(lines) * kLineUnits + kPaddingUnits * 2.0) * scale;
    box.alpha = kAlpha;
    return box;
}

// The box beside the pointer and inside the screen: to the right first, then up so its
// bottom edge is the pointer's, then pulled back from the right and the top edges. A box
// bigger than the screen starts at the corner rather than at a negative one.
[[nodiscard]] inline Box place(Box box, double pointer_x, double pointer_y, double screen_w,
                               double screen_h, double scale) {
    box.x = pointer_x + kOffsetX * scale;
    box.y = pointer_y + kOffsetY * scale - box.h;
    box.x = std::min(box.x, screen_w - box.w);
    box.y = std::min(box.y, screen_h - box.h);
    box.x = std::max(box.x, 0.0);
    box.y = std::max(box.y, 0.0);
    return box;
}

// How many lines a tooltip's text is: one per newline, at least one. An empty string is no
// tooltip at all, which the caller decides before asking.
[[nodiscard]] inline int32_t line_count(const char* text, int32_t length) {
    if (text == nullptr || length <= 0) return 0;
    int32_t lines = 1;
    for (int32_t i = 0; i < length; ++i) {
        if (text[i] == '\n') ++lines;
    }
    return lines;
}

}  // namespace farlands::ui::tooltip

#endif  // FARLANDS_UI_TOOLTIP_BOX_HPP
