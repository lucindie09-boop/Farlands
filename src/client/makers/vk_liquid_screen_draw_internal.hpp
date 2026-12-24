#ifndef FARLANDS_VK_LIQUID_SCREEN_DRAW_INTERNAL_HPP
#define FARLANDS_VK_LIQUID_SCREEN_DRAW_INTERNAL_HPP

// -----------------------------------------------------------------------------
// What the Liquid Lab's two draw .cpp files share: the game's colours as bytes, the
// pixel-size to draw-scale rule, the text centring, and the small button/option
// painters both halves use. Split out at the line cap.
// -----------------------------------------------------------------------------

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_ui.hpp"
#include "src/client/ui/vk_ui_font.hpp"
#include "src/client/ui/vk_widgets.hpp"

#include "ui/liquid_lab_panel.hpp"
#include "ui/widgets.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace vk1 {
namespace detail {
namespace lab_draw {

namespace panel = farlands::ui::liquid_lab_panel;

// The lab's own colours, the game's rgba floats as bytes.
inline constexpr UiColour kBackdrop{0, 0, 0, 140};              // black at 0.55
inline constexpr UiColour kPanelFill{33, 33, 33, 255};          // effect_background's texels
inline constexpr UiColour kTitleText{191, 242, 255, 255};       // (0.75, 0.95, 1.0) at 18 px
inline constexpr UiColour kSectionText{153, 217, 255, 255};     // (0.6, 0.85, 1.0) at 13 px
inline constexpr UiColour kRowLabel{217, 222, 230, 255};        // (0.85, 0.87, 0.9)
inline constexpr UiColour kValueText{250, 250, 204, 255};       // (0.98, 0.98, 0.8) at 12 px
inline constexpr UiColour kCaptionText{153, 191, 230, 255};     // (0.6, 0.75, 0.9) at 11 px
inline constexpr UiColour kStatusText{204, 230, 204, 255};      // (0.8, 0.9, 0.8)
inline constexpr UiColour kLiveText{242, 217, 153, 255};        // (0.95, 0.85, 0.6)
inline constexpr UiColour kWorldText{153, 230, 179, 255};       // (0.6, 0.9, 0.7)
inline constexpr UiColour kLivePanelFill{13, 15, 20, 230};      // (0.05, 0.06, 0.08, 0.9)
inline constexpr UiColour kPreviewEdge{255, 255, 255, 90};
inline constexpr UiColour kDropPanel{20, 20, 24, 255};

// The draw scale of a font_size in the game's pixels: the HUD's em is 32.22 px.
inline float px_scale(float font_px) { return hud_detail::font_scale(font_px); }

// The y a line of `font_px` text sits at inside a `h`-tall band, centred like the
// game's Labels inside their rows.
inline float text_y(UiRenderer& ui, float band_y, float band_h, float font_px) {
    const float line = static_cast<float>(ui.font().line_height) * px_scale(font_px);
    return band_y + (band_h - line) * 0.5f;
}

inline farlands::ui::Rect to_rect(const panel::Placement& p) {
    return farlands::ui::Rect{p.x, p.y, p.w, p.h};
}

// A small button for the lab's controls: the game's button art, label centred,
// `font_px` the game's own size (13 for the rows and the footer, 16 for the two
// toggle buttons, which never got a font_size override).
inline void draw_lab_button(UiRenderer& ui, const farlands::ui::Rect& rect,
                            const char* label, float font_px, bool hovered, bool pressed,
                            UiColour text) {
    draw_widget_button(ui, rect, font_px / 8.0f, label, hovered, pressed, text);
}

// An OptionButton: the same button plate, the selected item centred, and the small
// drop arrow at its right edge the game's theme draws.
inline void draw_option_button(UiRenderer& ui, const farlands::ui::Rect& rect,
                               const char* item, bool hovered, bool open) {
    draw_button_plate(ui, rect, hovered, open);
    const float ts = px_scale(13.0f);
    const std::string line = item != nullptr ? item : "";
    const float tw = static_cast<float>(text_width(ui.font(), line.c_str())) * ts;
    // The text keeps clear of the arrow: the game's OptionButton insets it.
    const float text_w = rect.w - 18.0f;
    const float tx = rect.x + (text_w - tw) * 0.5f + 4.0f;
    draw_line(ui, tx, text_y(ui, rect.y, rect.h, 13.0f), line, kRowLabel, ts);
    // The arrow: a small filled triangle, centred on the row's right inset.
    const float cx = rect.x + rect.w - 9.0f;
    const float cy = rect.y + rect.h * 0.5f;
    const float pts[6] = {cx - 3.5f, cy - 2.0f, cx + 3.5f, cy - 2.0f, cx, cy + 2.5f};
    ui.add_solid_polygon(pts, 3, open ? kRowLabel : UiColour{217, 222, 230, 200});
}

// The rectangle a texture of `src_w` x `src_h` occupies inside `box`, the game's
// KEEP_ASPECT_CENTERED: fit the aspect, centre the letterbox.
inline farlands::ui::Rect fit_inside(const farlands::ui::Rect& box, float src_w,
                                     float src_h) {
    if (box.w <= 0.0f || box.h <= 0.0f || src_w <= 0.0f || src_h <= 0.0f) return box;
    const float scale = std::min(box.w / src_w, box.h / src_h);
    const float w = src_w * scale;
    const float h = src_h * scale;
    return farlands::ui::Rect{box.x + (box.w - w) * 0.5f, box.y + (box.h - h) * 0.5f, w, h};
}

}  // namespace lab_draw
}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_LIQUID_SCREEN_DRAW_INTERNAL_HPP
