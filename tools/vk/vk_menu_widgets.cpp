// The settings page's own art. See vk_menu_widgets.hpp.

#include "tools/vk/vk_menu_widgets.hpp"

#include "tools/vk/vk_menu_internal.hpp"
#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_widgets.hpp"

#include "ui/ui_art.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {
namespace {

namespace art = farlands::ui::art;

// The frame a cell is drawn with: the panel's own white, weaker than a row's frame so
// nine cells read as one edge rather than nine boxes.
constexpr UiColour kSliceFrame{255, 255, 255, 150};

} // namespace

void draw_slice_panel(UiRenderer& ui, const farlands::ui::Rect& rect, float scale, UiColour frame,
                      UiColour fill) {
    const art::Rect box{rect.x, rect.y, rect.w, rect.h};
    const float cap = art::kPanelCap * scale;
    const art::Cells cells = art::nine_slice(box, cap);
    // The slab first: the game's panel image has see-through texels in its middle, and the
    // world behind it must not read through the page.
    ui.add_rect(rect.x, rect.y, rect.w, rect.h, fill);

    // Then the game's own panel image, stretched by the same nine-cell rule: the corners keep
    // their texels and the edges repeat along one axis. A run that could not load the image, or
    // a rectangle too small for its frame, keeps the flat frame this screen had before.
    const GuiSlice slice = ui.art_panel();
    const float span_u = slice.sprite.u1 - slice.sprite.u0;
    const float span_v = slice.sprite.v1 - slice.sprite.v0;
    const bool fits = rect.w > cap * 2.0f && rect.h > cap * 2.0f;
    if (span_u <= 0.0f || span_v <= 0.0f || !fits) {
        for (const art::Rect& corner : cells.corners) {
            ui.add_rect(corner.x, corner.y, corner.w, corner.h, frame);
        }
        for (const art::Rect& edge : cells.edges) {
            ui.add_rect(edge.x, edge.y, edge.w, edge.h, frame);
        }
        return;
    }

    // The sprite's cap as a fraction of its own span, so the corner holds one cap's worth of
    // texels whatever size the panel is drawn at.
    const float cu = span_u * slice.cap_u;
    const float cv = span_v * slice.cap_v;
    const float u0 = slice.sprite.u0;
    const float v0 = slice.sprite.v0;
    const float u1 = slice.sprite.u1;
    const float v1 = slice.sprite.v1;
    const UiColour tint{}; // the art's own colours, no modulate
    const auto quad = [&ui, tint](const art::Rect& cell, float ul, float vt, float ur,
                                  float vb) {
        ui.add_gui(cell.x, cell.y, cell.w, cell.h, ul, vt, ur, vb, tint);
    };
    quad(cells.corners[0], u0, v0, u0 + cu, v0 + cv);
    quad(cells.corners[1], u1 - cu, v0, u1, v0 + cv);
    quad(cells.corners[2], u0, v1 - cv, u0 + cu, v1);
    quad(cells.corners[3], u1 - cu, v1 - cv, u1, v1);
    quad(cells.edges[0], u0 + cu, v0, u1 - cu, v0 + cv);
    quad(cells.edges[1], u1 - cu, v0 + cv, u1, v1 - cv);
    quad(cells.edges[2], u0 + cu, v1 - cv, u1 - cu, v1);
    quad(cells.edges[3], u0, v0 + cv, u0 + cu, v1 - cv);
    quad(cells.centre, u0 + cu, v0 + cv, u1 - cu, v1 - cv);
}

void draw_section_band(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                       const char* title, UiColour band, UiColour text, float text_scale) {
    const float height = 13.0f * scale;
    ui.add_rect(rect.x, rect.y, rect.w, height, band);
    ui.add_rect(rect.x, rect.y + height, rect.w, std::max(0.25f, 0.25f * scale), kSliceFrame);
    draw_line(ui, rect.x + kTextInset * scale, rect.y + 3.0f * scale, title, text, text_scale);
}

void draw_spin_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale, const char* label,
                   const farlands::ui::Slider& slider, bool selected, bool hovered) {
    // The row's background and its label are the widget layer's, so a spin row and a
    // slider row sit in the list the same way.
    const WidgetColours colours;
    draw_row_background(ui, rect, scale, selected, hovered, colours);
    draw_line(ui, rect.x + 6.0f * scale, rect.y + 4.0f * scale, label, colours.text,
              scale * hud_detail::font_scale(hud_detail::kMenuFontUnits));

    // The box holds the value; the two buttons are the same height and a square each, at
    // the row's right end -- the order a spin box has: [ - ] [ value ] [ + ].
    char value[32] = {};
    if (slider.step >= 1.0 || slider.step == 0.0) {
        std::snprintf(value, sizeof(value), "%.0f", slider.value);
    } else {
        std::snprintf(value, sizeof(value), "%.2f", slider.value);
    }
    const float side = std::max(6.0f, 9.0f * scale);
    const float box_w = std::max(18.0f * scale, 26.0f * scale);
    const float plus_x = rect.right() - side - 2.0f * scale;
    const float box_x = plus_x - box_w - 2.0f * scale;
    const float minus_x = box_x - side - 2.0f * scale;
    const float top = rect.y + (rect.h - side) * 0.5f;

    const auto button = [&](float x, const char* glyph) {
        ui.add_rect(x, top, side, side, colours.track);
        const float edge = std::max(0.5f, 0.5f * scale);
        ui.add_rect(x, top, side, edge, colours.frame);
        ui.add_rect(x, top + side - edge, side, edge, colours.frame);
        ui.add_rect(x, top, edge, side, colours.frame);
        ui.add_rect(x + side - edge, top, edge, side, colours.frame);
        const float glyph_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
        const float width = static_cast<float>(text_width(ui.font(), glyph)) * glyph_scale;
        draw_line(ui, x + (side - width) * 0.5f, top + side * 0.18f, glyph, colours.text,
                  glyph_scale);
    };
    button(minus_x, "-");
    button(plus_x, "+");
    ui.add_rect(box_x, top, box_w, side, colours.hover);
    const float edge = std::max(0.5f, 0.5f * scale);
    ui.add_rect(box_x, top, box_w, edge, colours.frame);
    ui.add_rect(box_x, top + side - edge, box_w, edge, colours.frame);
    ui.add_rect(box_x, top, edge, side, colours.frame);
    ui.add_rect(box_x + box_w - edge, top, edge, side, colours.frame);
    const float text_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
    const float width = static_cast<float>(text_width(ui.font(), value)) * text_scale;
    draw_line(ui, box_x + (box_w - width) * 0.5f, top + side * 0.18f, value, colours.text,
              text_scale);
}

} // namespace detail
} // namespace vk1
