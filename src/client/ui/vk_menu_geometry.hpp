#ifndef FARLANDS_VK_MENU_GEOMETRY_HPP
#define FARLANDS_VK_MENU_GEOMETRY_HPP

// The pane's live box, and the two bands measured from its bottom edge.
//
// `vk_menu.hpp`'s `Menu` holds `panel_x_`, `panel_y_` and `panel_w_` but no height: the pane used
// to be the fixed 207 units of the inventory (`hud_detail::kPanelUnitsH`). The game's settings
// page stretches to the window's height instead (`settings_menu_frame.cpp` sizes the pane from
// the viewport), so the measured height has to live somewhere `Menu`'s own header does not have to
// grow. It lives here: one box, written by `Menu::begin` (`vk_menu.cpp`), read by the page's
// geometry (`vk_menu_page.cpp`) and its hit tests (`vk_menu_pointer.cpp`). A run that never calls
// `begin` falls back to the inventory's 207.

#include "ui/settings_geometry.hpp"

namespace vk1 {
namespace detail {

// One pane: the screen x, y and width in pixels, and the height, which is the number this file
// exists for. `window_h` is the whole viewport in pixels, because the pause column is centred on
// the page and the game's page is the viewport, not the pane.
struct PanelBox {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float window_h = 0.0f;
};

// The one box, a function-local static so every translation unit that reads it reads the same
// one: a namespace-scope `inline` variable would be the same object too, but a header included
// from four places stays a header of functions.
inline PanelBox& panel_box() {
    static PanelBox box;
    return box;
}

// The pane's height in interface units: what `begin` measured, or the inventory's 207 before it.
inline constexpr float kFallbackPanelH = 207.0f;
inline float panel_units_h() {
    const float measured = panel_box().h;
    return measured > 0.0f ? measured : kFallbackPanelH;
}

// The viewport's height in pixels: the page the pause column is centred in.
inline float window_px_h() {
    return panel_box().window_h > 0.0f ? panel_box().window_h : 0.0f;
}

// The footer's band at the pane's bottom: the game's 20-unit button, its bottom edge on the page's
// bottom less the 8-unit margin -- which the pane already stands off from the window
// (`build_scrolling_page` puts the action row at -(kUnitButtonH + kUnitMargin) + kUnitMargin).
inline float footer_top_units() {
    return panel_units_h() - farlands::ui::geometry::kButtonH;
}

// The body's last unit: the game's box stops 40 units short of the page's bottom -- its footer
// band is the 20-unit button, the 8-unit margin above and below it, and the 4-unit pane grow it
// keeps back -- so the buttons stand 12 units under it.
inline float body_bottom_units() {
    return panel_units_h() - 32.0f;
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MENU_GEOMETRY_HPP
