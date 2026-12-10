#ifndef FARLANDS_UI_UI_ART_HPP
#define FARLANDS_UI_UI_ART_HPP

// -----------------------------------------------------------------------------
// The UI art's nine-slice rule, without the art.
//
// The game's panels are `assets/textures/gui/*.png` drawn through `src/godot_bindings/
// ui_art.cpp`: each image has a cap the stretch leaves alone and a middle it repeats.
// The caps there are measured off the images and written down (`kButtonCap = 4` on a
// 200 x 20 button, `kPanelCap = 4` on a 32 x 32 panel, `kTooltipCap = 2`), and the
// stretch itself is the engine's `StyleBox`. V1 has no textures in its HUD: its panels
// are rectangles. This header is the half that still applies -- where the nine cells go
// for a destination rectangle, with the caps never crossing each other -- so a panel
// drawn as nine rectangles has the same frame and the same stretched edges the atlas
// gives, and a test pins the arithmetic instead of a picture.
//
// Engine-free and header-only: the test binary's source list is fixed.
// -----------------------------------------------------------------------------

#include <algorithm>

namespace farlands {
namespace ui {
namespace art {

// A rectangle in UI pixels, the renderer's own unit. Deliberately not `SettingsRect`
// or the pointer's hit `Rect`: this is a drawing rule and it owns its own numbers.
struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    [[nodiscard]] float right() const { return x + w; }
    [[nodiscard]] float bottom() const { return y + h; }
};

// The caps measured off the game's images (`ui_art.cpp`). A caller that adds an image
// adds its cap here, so two screens cannot disagree about how much is a corner.
inline constexpr float kButtonCap = 4.0f;
inline constexpr float kPanelCap = 4.0f;   // effect_background.png, 32 x 32
inline constexpr float kSliderCap = 4.0f;  // slider_button.png, 200 x 20
inline constexpr float kTooltipCap = 2.0f; // tooltip.png, 100 x 100

// The four caps of one drawn slice, after the clamp: the corner a side can keep is at
// most half the rectangle, so a 3 x 3 box with a cap of 4 keeps 1.5 a side and the
// cells still tile the rectangle exactly (an unclamped cap would draw corners on top of
// each other, which is the one way a nine-slice can look broken).
struct Caps {
    float left = 0.0f;
    float right = 0.0f;
    float top = 0.0f;
    float bottom = 0.0f;
};

[[nodiscard]] inline Caps clamp_caps(const Rect& rect, float cap) {
    const float safe = std::max(0.0f, cap);
    Caps out;
    out.left = std::min(safe, std::max(0.0f, rect.w) * 0.5f);
    out.right = out.left;
    out.top = std::min(safe, std::max(0.0f, rect.h) * 0.5f);
    out.bottom = out.top;
    return out;
}

// The nine destination cells, in the order a drawing walks them. Each cell is a
// rectangle the caller fills: the four corners keep their source size, the four edges
// stretch along one axis, and the centre fills the rest. A zero-size rectangle gives
// nine zero-size cells rather than a negative one.
struct Cells {
    Rect corners[4];  // top-left, top-right, bottom-left, bottom-right
    Rect edges[4];    // top, right, bottom, left
    Rect centre;
};

[[nodiscard]] inline Cells nine_slice(const Rect& rect, float cap) {
    const Caps caps = clamp_caps(rect, cap);
    const float w = std::max(0.0f, rect.w);
    const float h = std::max(0.0f, rect.h);
    const float mid_w = std::max(0.0f, w - caps.left - caps.right);
    const float mid_h = std::max(0.0f, h - caps.top - caps.bottom);
    const float mid_x = rect.x + caps.left;
    const float mid_y = rect.y + caps.top;

    Cells out;
    out.corners[0] = {rect.x, rect.y, caps.left, caps.top};
    out.corners[1] = {rect.x + w - caps.right, rect.y, caps.right, caps.top};
    out.corners[2] = {rect.x, rect.y + h - caps.bottom, caps.left, caps.bottom};
    out.corners[3] = {rect.x + w - caps.right, rect.y + h - caps.bottom, caps.right,
                      caps.bottom};
    out.edges[0] = {mid_x, rect.y, mid_w, caps.top};
    out.edges[1] = {rect.x + w - caps.right, mid_y, caps.right, mid_h};
    out.edges[2] = {mid_x, rect.y + h - caps.bottom, mid_w, caps.bottom};
    out.edges[3] = {rect.x, mid_y, caps.left, mid_h};
    out.centre = {mid_x, mid_y, mid_w, mid_h};
    return out;
}

} // namespace art
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_UI_ART_HPP
