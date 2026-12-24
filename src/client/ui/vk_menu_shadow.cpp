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

#include "src/client/ui/vk_menu.hpp"

#include "src/client/ui/vk_menu_internal.hpp"
#include "src/client/ui/vk_ui.hpp"
#include "src/client/ui/vk_menu_widgets.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

namespace categories = farlands::ui::categories;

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
    const farlands::ui::Rect column{panel_x_ + (panel_w_ + kRailGapUnits) * s,
                                    panel_y_ + kBodyTopUnits * s, kRailWidthUnits * s, column_h};
    // The rail stands in the page's margin, not in the pane, so nothing clips it but the screen.
    const farlands::ui::Rect screen{0.0f, 0.0f, static_cast<float>(extent.width),
                                    static_cast<float>(extent.height)};
    draw_section_plate(ui, column, screen, s);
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
        const farlands::ui::Rect pane{panel_x_ + kRowInset * scale, body.y,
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
        const farlands::ui::Rect section{panel_x_ + inset * scale, top, grid_w * scale, height};
        draw_section_plate(ui, section, pane, scale);
    }
}

} // namespace detail
} // namespace vk1
