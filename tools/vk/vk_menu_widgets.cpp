// The settings page's own art. See vk_menu_widgets.hpp.

#include "tools/vk/vk_menu_widgets.hpp"

#include "tools/vk/vk_menu_internal.hpp"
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
    const art::Cells cells = art::nine_slice(box, art::kPanelCap * scale);
    // The centre first: it is the largest cell and the eight around it are drawn on top,
    // so a rounding error at a corner is covered by the corner rather than the other way.
    ui.add_rect(cells.centre.x, cells.centre.y, cells.centre.w, cells.centre.h, fill);
    for (const art::Rect& corner : cells.corners) {
        ui.add_rect(corner.x, corner.y, corner.w, corner.h, frame);
    }
    for (const art::Rect& edge : cells.edges) {
        ui.add_rect(edge.x, edge.y, edge.w, edge.h, frame);
    }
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
              scale * 0.55f);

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
        const float glyph_scale = scale * 0.5f;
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
    const float text_scale = scale * 0.5f;
    const float width = static_cast<float>(text_width(ui.font(), value)) * text_scale;
    draw_line(ui, box_x + (box_w - width) * 0.5f, top + side * 0.18f, value, colours.text,
              text_scale);
}

} // namespace detail
} // namespace vk1
