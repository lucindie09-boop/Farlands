// The settings page's own art. See vk_menu_widgets.hpp.

#include "src/client/ui/vk_menu_widgets.hpp"

#include "src/client/ui/vk_menu_internal.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_widgets.hpp"

#include "ui/ui_art.hpp"

#include "ui/inventory_effects.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {
namespace {

namespace art = farlands::ui::art;
namespace fx = farlands::ui::inventory_effects;

// The frame a cell is drawn with: the panel's own white, weaker than a row's frame so
// nine cells read as one edge rather than nine boxes.
constexpr UiColour kSliceFrame{255, 255, 255, 150};

// The game's section-shadow numbers, in interface units (`kSectionShadowAlpha`,
// `kUnitSectionShadowBlur`, `kUnitSectionShadowOffset`); the corner radius is the game's own 6.
constexpr float kPlateAlpha = 0.3375f;
constexpr float kPlateBlur = 10.0f;
constexpr float kPlateCorner = 6.0f;
constexpr float kPlateDrop = 2.0f;
// The halo is cut into this many cells a side, and each rounded corner into this many: the
// shader's rounded box is then the grid's own corners, each carrying the alpha there. The plain
// face is its own cell, and that cell's corners have to sit *inside* the corner radius -- a cell
// whose corners are the section's own corners carries the corner's reduced alpha (0.285, not
// 0.3375) across the whole face, which is a plate that reads weaker than the game's.
constexpr int32_t kHaloSteps = 5;
constexpr int32_t kCornerSteps = 2;

// The game's `section_shadow.gdshader` at a pixel: the rounded box's distance -- negative inside,
// positive outside, the corner radius taken out of both half extents and added back outside the
// length -- and the black the shader writes there. The box is the section dropped by its own 2
// units, so the halo hangs lower than it stands above.
float plate_alpha_at(float px, float py, const farlands::ui::Rect& section, float blur,
                     float corner, float drop) {
    const float cx = section.x + section.w * 0.5f;
    const float cy = section.y + section.h * 0.5f + drop;
    const float hx = std::max(0.0f, section.w * 0.5f - corner);
    const float hy = std::max(0.0f, section.h * 0.5f - corner);
    const float qx = std::fabs(px - cx) - hx;
    const float qy = std::fabs(py - cy) - hy;
    const float ox = std::max(qx, 0.0f);
    const float oy = std::max(qy, 0.0f);
    const float outside = std::sqrt(ox * ox + oy * oy);
    const float inside = std::min(std::max(qx, qy), 0.0f);
    const float distance = outside + inside - corner;
    return kPlateAlpha * (1.0f - fx::smoothstep(0.0f, blur, std::max(distance, 0.0f)));
}

} // namespace

void draw_section_plate(UiRenderer& ui, const farlands::ui::Rect& section,
                        const farlands::ui::Rect& clip, float unit) {
    // The plate behind one section, in screen pixels: the section's own face and the halo the
    // shader puts round it, on all four sides and round its corners. The node the game hands the
    // shader is the section grown by the halo, so the plate is a grid over that node --
    // `kHaloSteps` cells across each halo, one across the face -- and every corner of a cell
    // carries the shader's own alpha there, which the batch blends across the cell. `clip` is
    // the pane: the halo reaches past the section, and the game's scroll is what stops it.
    if (section.w <= 0.0f || section.h <= 0.0f) return;
    const float blur = kPlateBlur * unit;
    const float corner = kPlateCorner * unit;
    const float drop = kPlateDrop * unit;
    if (!(blur > 0.0f)) return;
    // The box the shader measures from, and the node's own edges: the halo in `kHaloSteps` cells
    // a side, a corner band, the face, the far corner band, the far halo.
    const float box_top = section.y + drop;
    const float box_bottom = section.y + section.h + drop;
    // A section shorter or narrower than two radii has no plain face to cut out.
    const float radius = std::max(corner, std::min(corner, std::min(section.w, section.h) * 0.5f));
    constexpr int32_t kEdges = kHaloSteps * 2 + kCornerSteps * 2 + 2;
    float xs[kEdges] = {};
    float ys[kEdges] = {};
    // One axis' edges: halo, corner band, face, far corner band, far halo. Cells between a
    // repeated pair collapse to zero width and are dropped by the loop below.
    const auto fill_axis = [&](float* e, float lo, float hi) {
        int32_t n = 0;
        for (int32_t i = 0; i <= kHaloSteps; ++i) {
            e[n++] = lo - blur + blur * static_cast<float>(i) / static_cast<float>(kHaloSteps);
        }
        for (int32_t i = 1; i <= kCornerSteps; ++i) {
            e[n++] = lo + radius * static_cast<float>(i) / static_cast<float>(kCornerSteps);
        }
        e[n++] = hi - radius;
        for (int32_t i = kCornerSteps - 1; i >= 1; --i) {
            e[n++] = hi - radius * static_cast<float>(i) / static_cast<float>(kCornerSteps);
        }
        e[n++] = hi;
        for (int32_t i = 1; i <= kHaloSteps; ++i) {
            e[n++] = hi + blur * static_cast<float>(i) / static_cast<float>(kHaloSteps);
        }
    };
    fill_axis(xs, section.x, section.x + section.w);
    fill_axis(ys, box_top, box_bottom);
    for (int32_t row = 0; row + 1 < kEdges; ++row) {
        for (int32_t col = 0; col + 1 < kEdges; ++col) {
            const float x0 = xs[col];
            const float x1 = xs[col + 1];
            const float y0 = ys[row];
            const float y1 = ys[row + 1];
            const uint8_t a00 = fx::alpha_byte(plate_alpha_at(x0, y0, section, blur, corner, drop));
            const uint8_t a10 = fx::alpha_byte(plate_alpha_at(x1, y0, section, blur, corner, drop));
            const uint8_t a11 = fx::alpha_byte(plate_alpha_at(x1, y1, section, blur, corner, drop));
            const uint8_t a01 = fx::alpha_byte(plate_alpha_at(x0, y1, section, blur, corner, drop));
            if (a00 == 0 && a10 == 0 && a11 == 0 && a01 == 0) continue;
            // The pane clips the halo at its own edge, the way the game's scroll does.
            const float left = std::max(x0, clip.x);
            const float right = std::min(x1, clip.x + clip.w);
            const float top = std::max(y0, clip.y);
            const float bottom = std::min(y1, clip.y + clip.h);
            if (right - left <= 0.5f || bottom - top <= 0.5f) continue;
            const float corners[4][2] = {
                {left, top}, {right, top}, {right, bottom}, {left, bottom}};
            const UiColour colours[4] = {{0, 0, 0, a00}, {0, 0, 0, a10}, {0, 0, 0, a11},
                                         {0, 0, 0, a01}};
            ui.add_solid_quad_colours(corners, colours);
        }
    }
}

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

namespace {

// The game's heading icons: `kUnitHeadingIconW` a button, `kUnitRowGap` between them, and the
// three of them at the grid's right end, because the heading's label fills the row
// (`make_heading_row` gives it `SIZE_EXPAND_FILL`).
constexpr float kHeadingIconW = 10.0f;
constexpr float kHeadingIconGap = 2.0f;

void note_icons_once() {
    static bool printed = false;
    if (printed) return;
    printed = true;
    std::printf("[v1] chrome: heading icons 10 units, export import reset, beside the title\n");
}

} // namespace

float heading_title_width(UiRenderer& ui, float scale, std::string_view title) {
    const float text_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
    const std::string text(title);
    return static_cast<float>(text_width(ui.font(), text.c_str())) * text_scale;
}

farlands::ui::Rect heading_icon_rect(const farlands::ui::Rect& band, float scale, float title_w,
                                     int32_t which) {
    if (which < 0 || which > 2 || band.w <= 0.0f) return farlands::ui::Rect{};
    const float icon = kHeadingIconW * scale;
    const float gap = kHeadingIconGap * scale;
    // The id is `press_share`'s (0 reset, 1 export, 2 import); the slot is the game's order.
    const int32_t slot = which == 0 ? 2 : which - 1;
    // The game's heading row is a shrink-centred HBox -- the label then its three icons, 2 units
    // apart (`make_heading_row`) -- so the icons follow the text rather than ending on the grid's
    // right edge.
    const float left = band.x + title_w + gap;
    const float top = band.y + (band.h - icon) * 0.5f;
    return farlands::ui::Rect{left + static_cast<float>(slot) * (icon + gap), top, icon, icon};
}

void draw_heading_label(UiRenderer& ui, const farlands::ui::Rect& band, float scale,
                        std::string_view title) {
    if (band.w <= 0.0f) return;
    // The label starts on the band's left edge, which is the grid's: the game's heading label
    // fills the row and the icons stand at its right end.
    const float text_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
    const float text_h = static_cast<float>(ui.font().line_height) * text_scale;
    draw_line(ui, band.x, band.y + (band.h - text_h) * 0.5f, std::string(title), kCategoryColour,
              text_scale);
}

void draw_heading_icons(UiRenderer& ui, const farlands::ui::Rect& band, float scale,
                        std::string_view title) {
    if (band.w <= 0.0f) return;
    note_icons_once();
    draw_heading_label(ui, band, scale, title);
    // Export, import, then reset: the game's order, and every one of them live -- V1 has the
    // codec behind the first two (`vk_menu_codes.cpp`), and the third resets the section.
    const float title_w = heading_title_width(ui, scale, title);
    draw_icon_button(ui, heading_icon_rect(band, scale, title_w, 1), ui.art_export(), false, false,
                     255);
    draw_icon_button(ui, heading_icon_rect(band, scale, title_w, 2), ui.art_import(), false, false,
                     255);
    draw_icon_button(ui, heading_icon_rect(band, scale, title_w, 0), ui.art_undo(), false, false,
                     255);
}

} // namespace detail
} // namespace vk1
