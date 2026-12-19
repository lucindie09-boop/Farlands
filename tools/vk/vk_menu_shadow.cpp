// The plate behind each settings section, and the fade at the pane's edges: the game's
// `section_shadow.gdshader` and `settings_menu_frame.cpp`'s pane mask, drawn as grids of quads.
//
// The game builds one shader panel per section (`settings_menu_frame_jumps.cpp`,
// `build_section_shadows`) and keeps it behind the section while the page scrolls
// (`place_section_shadows`). V1 has no node tree, so the plate is a soft rounded box pushed into
// the UI batch: sampled on a grid so all four edges soften.
//
// The numbers are the game's own, from `SettingsMenu`'s metric block
// (`src/godot_bindings/settings_menu.hpp`): alpha 0.3375, a 10-unit blur, a 6-unit corner and a
// 2-unit drop. They are literals here rather than a shared header because the plate is the only
// reader of them until the page's geometry moves into one.
//
// It goes into the UI batch and not the overlay's mark batch for one reason: the overlay is
// recorded in the world pass, before the HUD lays the menu out, so a section's rect is not
// known when that batch is built. The two batches blend the same way and the panel is drawn
// before the rows, so what a frame shows is the game's order.
//
// Sized in interface units, times the panel's own scale, so the plate grows with the page
// rather than sitting at one window's size.

#include "tools/vk/vk_menu.hpp"

#include "tools/vk/vk_menu_internal.hpp"
#include "tools/vk/vk_ui.hpp"
#include "tools/vk/vk_menu_widgets.hpp"

#include "ui/inventory_effects.hpp"
#include "ui/sheen_math.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

namespace categories = farlands::ui::categories;
namespace fx = farlands::ui::inventory_effects;
namespace sheen = farlands::ui::sheen;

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
float plate_alpha_at(float px, float py, const sheen::Rect& section, float blur, float corner,
                     float drop) {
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

// The plate behind one section, in screen pixels: the section's own face and the halo the shader
// puts round it, on all four sides and round its corners. The node the game hands the shader is
// the section grown by the halo, so the plate is a grid over that node -- `kHaloSteps` cells
// across each halo, one across the face -- and every corner of a cell carries the shader's own
// alpha there, which the batch blends across the cell. `clip` is the pane: the halo reaches past
// the section, and the game's scroll is what stops it.
void push_plate(UiRenderer& ui, const sheen::Rect& section, const sheen::Rect& clip, float unit) {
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

// Prints the plate's numbers once, on the first page that draws them.
void note_plate_once() {
    static bool printed = false;
    if (printed) return;
    printed = true;
    std::printf("[v1] chrome: plates 0.34 blur 10 drop 2, edge fade 12 inside the pane\n");
}

} // namespace

// The game gives the section-jump column the same plate a section gets: one ColorRect with the
// section_shadow shader behind the whole column, the rect the buttons' own span, grown by the
// halo and dropped by the offset (`build_section_jumps`, `settings_menu_frame_jumps.cpp:94-117`).
void Menu::draw_rail_shadow(UiRenderer& ui, VkExtent2D extent, float hud_scale) const {
    const int32_t count = section_count();
    if (count <= 1) return;
    const float s = scale_ > 0.0f ? scale_ : hud_scale;
    if (s <= 0.0f) return;
    // The column is its buttons and the gap between them: `kUnitButtonH * n + kUnitGap * (n - 1)`.
    const float column_h =
        (static_cast<float>(count) * kRailAdvanceUnits - kRailGapUnits) * s;
    const sheen::Rect column{panel_x_ + (panel_w_ + kRailGapUnits) * s,
                             panel_y_ + kBodyTopUnits * s, kRailWidthUnits * s, column_h};
    // The rail stands in the page's margin, not in the pane, so nothing clips it but the screen.
    const sheen::Rect screen{0.0f, 0.0f, static_cast<float>(extent.width),
                             static_cast<float>(extent.height)};
    push_plate(ui, column, screen, s);
}

void Menu::draw_section_shadows(UiRenderer& ui, float scale) const {
    if (flow_.mode() == ScreenMode::kPause || !grid_page()) return;
    const farlands::ui::Rect body = body_rect();
    if (body.h <= 0.0f) return;
    note_plate_once();
    const float scroll = clamped_scroll();
    // The Settings page's categories, or a table page's sections: both are the game's grid, one
    // heading a section and a line a row pair.
    const bool settings = page_ == kSettingsPage;
    const farlands::ui::table::Page* table = settings ? nullptr : current_page();
    if (!settings && table == nullptr) return;
    const int32_t count =
        settings ? kSettingsCategoryCount : static_cast<int32_t>(table->section_count);
    for (int32_t i = 0; i < count; ++i) {
        // A section is its heading and the lines under it, which is how the rail walks the
        // page: one line for the heading, then half a line a row pair. The height uses the
        // grid's own rule, so it ends where the next heading starts.
        const int32_t heading =
            settings ? categories::heading_line(kSettingsCategories, kSettingsCategoryCount,
                                                static_cast<size_t>(i))
                     : page_heading_line(*table, i);
        // The category's own line count, not half its rows rounded up: a category of two lists is
        // as tall as its longer list (`lines_of`), so Crosshair's nine left rows stand a line
        // further down than its seven right ones.
        const int32_t lines = settings ? categories::lines_of(kSettingsCategories[i])
                                       : page_lines_of(table->sections[i]);
        // The plate starts on the same line grid the rows and the heading use, the section gap
        // included: without it a plate starts one gap above its own heading.
        const float top = panel_y_ + line_units(heading, i) * scale - scroll;
        // The section ends on its last row's bottom, which is the heading's 4-unit gap and the
        // rows' own pitch: the game's plate is the heading row and the grids, nothing more.
        const float height = static_cast<float>(lines) * kRowAdvance * scale;
        // A section wholly outside the frame is skipped; a half-out one keeps its true box, so
        // the halo stays on the section's own edge and the pane is what cuts it.
        if (top + height <= body.y || top >= body.y + body.h) continue;
        // The section is the rows' own grid -- the game's 352 units, 24 in from the box's edges
        // -- and the pane is the clip: the halo reaches past the section and the scroll stops it.
        const sheen::Rect pane{panel_x_ + kRowInset * scale, body.y,
                               panel_w_ * scale - 2.0f * kRowInset * scale, body.h};
        // The plate covers the page's own grid: the Controls page's wider 392 units, a shader's
        // own page 412 (its bool rows are 202-unit cells), every other page 352 -- all 24 in
        // from their boxes.
        const bool bind_cells = page_ == kControlsPage;
        const bool shader_page = shader_open_ >= 0;
        const float inset = bind_cells ? kBindGridInsetUnits
                                       : (shader_page ? kShaderGridInsetUnits : kGridInsetUnits);
        const float grid_w = bind_cells ? kBindGridWidthUnits
                                        : (shader_page ? kShaderGridWidthUnits : kGridWidthUnits);
        const sheen::Rect section{panel_x_ + inset * scale, top, grid_w * scale, height};
        push_plate(ui, section, pane, scale);
    }
}

} // namespace detail
} // namespace vk1
