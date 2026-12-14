#ifndef FARLANDS_VK_MENU_INTERNAL_HPP
#define FARLANDS_VK_MENU_INTERNAL_HPP

// What the menu's files share: the page's numbers in atlas units, its colours, the pages the
// screen walks, and the one conversion from a row's `Value` to the number a knob takes.
//
// The shape is the game's (`SettingsMenu::build_settings_page`, settings_menu_pages.cpp:152):
// ONE scrolling Settings page whose categories are the headings of `settings_areas()`, plus the
// pages that stand apart from it -- Controls, the file's Shaders page and V1's own bindings.
// V1's Vulkan rows are the page's last category, labelled as V1's because no game page has them.
//
// `inline` because more than one translation unit reads them; a `const` in an anonymous
// namespace would be a second copy in each file, which is the thing this tree avoids.

#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_menu.hpp"
#include "tools/vk/vk_menu_geometry.hpp"

#include "ui/settings_categories.hpp"
#include "ui/settings_geometry.hpp"
#include "ui/settings_schema.hpp"
#include "ui/settings_table.hpp"
#include "ui/v1_settings_table.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>

namespace vk1 {
namespace detail {

// The panel is the inventory's: the same 218 x 207 atlas at the screen's scale, centred. Two
// screens that belong to the same game should not be two sizes.
inline constexpr float kPanelUnitsW = hud_detail::kPanelUnitsW;
inline constexpr float kPanelUnitsH = hud_detail::kPanelUnitsH;
// The settings page's own box, the game's 400 units: two cells of 172 (a 150-unit option, the
// 20-unit reset column and their gap) plus the frame and the scrollbar. The inventory's 218 is
// one column wide and cuts every label in half at this scale.
inline constexpr float kSettingsPanelWUnits = 400.0f;

// The body's line grid, in interface units from the game's own measure (`settings_geometry.hpp`):
// a header band, then a line a row pair. A row is the game's 20-unit button and 4 units under it,
// a heading a line of its own, and a section ends with its 24-unit gap.
inline constexpr float kHeadingY = 8.0f;
// The page's own stack, top to bottom (`build_scrolling_page`): a 20-unit title band, the 20-unit
// search field under it, the 8-unit gap and margin under that, then the box. The box carries a
// 14-unit pad inside its scroll -- the plate's 10-unit halo and 4 more -- so the content starts on
// the 62nd unit and the first row on the 90th.
inline constexpr float kTitleBandUnits = 20.0f;
inline constexpr float kFirstSectionY = 54.0f;
inline constexpr float kRowHeightUnits = farlands::ui::geometry::kRowH;
inline constexpr float kRowAdvance = farlands::ui::geometry::kRowAdvance;
// The game leaves 6 units more than the bare pitch between a heading and its first row.
inline constexpr float kHeadingGapUnits = 6.0f;
inline constexpr float kSectionGapUnits = farlands::ui::geometry::kSectionGap;
inline constexpr float kRowInset = farlands::ui::geometry::kMargin;
// A row's cell, and where the grid of them starts: the game's 172-unit cell (a 150-unit option,
// a 2-unit gap and the 20-unit reset column) with its two columns standing 24 units in from the
// 400-unit box's edges, which is what centres the 352-unit grid in it.
inline constexpr float kCellWidthUnits = farlands::ui::geometry::kCellW;
inline constexpr float kGridInsetUnits = farlands::ui::geometry::kGridInset;
inline constexpr float kGridWidthUnits = farlands::ui::geometry::kGridW;
// The pause column's one button, the game's `kUnitButtonW` wide and centred (`build_pause_page`).
inline constexpr float kPauseButtonWUnits = farlands::ui::geometry::kButtonW;
inline constexpr float kTextInset = 12.0f;
// The gap between the two cells of a line: the game's `kUnitColGap`.
inline constexpr float kColumnGap = farlands::ui::geometry::kColGap;
// The Controls page's cell, which is wider than every other page's: its button is the game's
// option plus 20 units (`make_widget_button(String(""), kUnitOptionW + 20.0)` in
// `settings_menu_controls.cpp`), so a cell is a 170-unit button, the 2-unit gap and the 20-unit
// undo -- 192 units -- and two of them with their 8-unit gap are 392, which the page's own
// 440-unit box (kBindPanelWUnits) then stands 24 in from its edges like every other page.
inline constexpr float kBindOptionWUnits = farlands::ui::geometry::kOptionW + 20.0f;
inline constexpr float kBindCellWidthUnits =
    kBindOptionWUnits + farlands::ui::geometry::kOptionGap + farlands::ui::geometry::kResetW;
inline constexpr float kBindGridWidthUnits = kBindCellWidthUnits * 2.0f + kColumnGap;
inline constexpr float kBindGridInsetUnits = 24.0f;
// The game sizes the page's box from its grid: `box_w = grid_w + 48`
// (`settings_menu_frame.cpp:137-161`), so the Controls page's box is 440 units and its 392-unit
// grid still stands 24 in from each edge. Every other page keeps the 400-unit box.
inline constexpr float kBindPanelWUnits = kBindGridWidthUnits + 48.0f;
// A shader's own page: the game gives its bool row a fixed 180-unit button
// (`make_widget_button(String(""), 180.0)` in `settings_menu_pages_settings.cpp:330`), so that
// row's cell is a 180-unit button, the 2-unit gap and the 20-unit undo -- 202 units -- and the
// page's grid, which must cover it, is 412 in a 460-unit box. Every other row on that page keeps
// the usual 172-unit cell.
inline constexpr float kShaderOptionWUnits = 180.0f;
inline constexpr float kShaderCellWidthUnits =
    kShaderOptionWUnits + farlands::ui::geometry::kOptionGap + farlands::ui::geometry::kResetW;
inline constexpr float kShaderGridWidthUnits = kShaderCellWidthUnits * 2.0f + kColumnGap;
inline constexpr float kShaderGridInsetUnits = 24.0f;
inline constexpr float kShaderPanelWUnits = kShaderGridWidthUnits + 48.0f;
// The search field, between the title and the body: the game's 172.5 x 20, centred.
inline constexpr float kSearchTopUnits = 12.0f;
inline constexpr float kSearchWidthUnits = farlands::ui::geometry::kSearchW;
inline constexpr float kSearchHeightUnits = farlands::ui::geometry::kSearchH;
// The rail's buttons, outside the panel on the right: one a category, the lit one brighter.
// The game sizes the column from its longest entry, `Advanced Rendering`, plus the button's
// bevel and 4 units of air a side (`jump_w = name_w + kButtonCapTexels * 4.0`,
// `settings_menu_frame.cpp:109`). Measured on the game's own settings screenshot, the button is
// 141 px across at that window's 1.6875 px a unit, so 84 units. This page's own sixth title is
// `Vulkan`, which fits inside that.
inline constexpr float kRailWidthUnits = 84.0f;
inline constexpr float kRailHeightUnits = 20.0f;
inline constexpr float kRailAdvanceUnits = 24.0f;
inline constexpr float kRailGapUnits = farlands::ui::geometry::kGap;
// Back and Done, in the footer band under the body: the game's 20 units tall, the width shared
// between them.
inline constexpr float kFooterButtonHUnits = farlands::ui::geometry::kButtonH;
// The two footer buttons are the page's action row: the game separates them by `kUnitColGap`.
inline constexpr float kFooterGapUnits = farlands::ui::geometry::kColGap;
// A row's reset arrow: the game's `kUnitUndoW` column at the row's right end.
inline constexpr float kResetWUnits = farlands::ui::geometry::kResetW;
// The body is the page between the header band and the footer: its first row's top and the
// footer band's top, both in interface units from the panel's top edge. The search field sits in
// the band above the body, so the body starts below it -- 8 units under the field's 20-unit box,
// which is the game's 48th unit -- while the heading under it starts 14 units further in. The
// bottom is live -- the pane takes its height from the window -- so the pages read
// `body_bottom_units()` (`vk_menu_geometry.hpp`) and this constant is only the inventory-sized
// fallback.
inline constexpr float kBodyTopUnits = 36.0f;
inline constexpr float kBodyBottomUnits = kPanelUnitsH - 32.0f;

// A line's top in interface units from the pane's top edge: the first section's line, the row
// grid, and a section gap for every section above it. The page's geometry, its plates and its
// jumps all place a line this way, so the gap is added in one place rather than three.
//
// The gap is the game's 28 units and not its 24-unit `kUnitSectionGap`: the VBox puts its own
// 4-unit separation on both sides of the gap node (`build_scrolling_page`), and the node carries
// the rest, so a section stands 4 + 20 + 4 under the last row of the one above it.
[[nodiscard]] inline float line_units(int32_t line, int32_t category) {
    return kFirstSectionY + static_cast<float>(line) * kRowAdvance +
           static_cast<float>(category) * (kSectionGapUnits + farlands::ui::geometry::kRowGap);
}

// ---- A table page's grid ---------------------------------------------------
//
// A page whose rows come from a table (the file's Shaders page) is built by the same
// `build_scrolling_page` the settings page is: one heading a section, then that section's rows
// two to a line in the game's two-column grid (`settings_menu_frame.cpp`'s `build_grid`). The
// rule is `categories::place_of`'s with no split, because a table section is one list.
struct PagePlace {
    int32_t line = 0;
    int32_t column = 0;
};

// The lines a section's heading takes: one, or none when the section names no title -- the
// game adds the heading row only for a section that has one (`build_scrolling_page`), which is
// how a shader's own page starts on its first row.
[[nodiscard]] inline int32_t page_head_lines(const farlands::ui::Section& section) {
    return section.title.empty() ? 0 : 1;
}

// The lines a section occupies: its heading's line, then one a row pair.
[[nodiscard]] inline int32_t page_lines_of(const farlands::ui::Section& section) {
    return page_head_lines(section) + (static_cast<int32_t>(section.row_count) + 1) / 2;
}

// How many lines the whole page occupies.
[[nodiscard]] inline int32_t page_line_count(const farlands::ui::table::Page& page) {
    int32_t lines = 0;
    for (size_t i = 0; i < page.section_count; ++i) lines += page_lines_of(page.sections[i]);
    return lines;
}

// The line a section's heading sits on.
[[nodiscard]] inline int32_t page_heading_line(const farlands::ui::table::Page& page,
                                               int32_t which) {
    int32_t line = 0;
    for (int32_t i = 0; i < which && i < static_cast<int32_t>(page.section_count); ++i) {
        line += page_lines_of(page.sections[i]);
    }
    return line;
}

// The page index a section's rows start on, or the page's row count past the last section.
[[nodiscard]] inline int32_t page_first_row(const farlands::ui::table::Page& page, int32_t which) {
    int32_t first = 0;
    for (int32_t i = 0; i < which && i < static_cast<int32_t>(page.section_count); ++i) {
        first += static_cast<int32_t>(page.sections[i].row_count);
    }
    return first;
}

// The section a page index belongs to, or -1.
[[nodiscard]] inline int32_t page_section_of(const farlands::ui::table::Page& page, int32_t index) {
    if (index < 0) return -1;
    int32_t seen = 0;
    for (size_t i = 0; i < page.section_count; ++i) {
        seen += static_cast<int32_t>(page.sections[i].row_count);
        if (index < seen) return static_cast<int32_t>(i);
    }
    return -1;
}

// The place of one row, by page index: the line it shares with at most one other row.
[[nodiscard]] inline PagePlace page_place_of(const farlands::ui::table::Page& page, int32_t index) {
    PagePlace place;
    if (index < 0) return place;
    int32_t line = 0;
    int32_t seen = 0;
    for (size_t i = 0; i < page.section_count; ++i) {
        const int32_t here = static_cast<int32_t>(page.sections[i].row_count);
        if (index < seen + here) {
            const int32_t within = index - seen;
            place.line = line + page_head_lines(page.sections[i]) + within / 2;
            place.column = within % 2;
            return place;
        }
        seen += here;
        line += page_lines_of(page.sections[i]);
    }
    place.line = line > 0 ? line - 1 : 0;
    return place;
}

// The footer's grey: readable on the panel without shouting.
inline constexpr UiColour kHintColour{190, 190, 190, 255};
// The slab the panel is drawn on: near-black with a little transparency, so the world
// behind it is still felt but a white line reads at every size.
inline constexpr UiColour kPanelColour{28, 28, 32, 232};

// The row's value as the one number the parent's knobs take: a toggle reads 0 or 1, a
// slider its number, a choice its index. One body for both readers -- the public `value`
// and the change list a menu hands its parent -- because a row that read one way to the
// screen and another to the knob would apply something nobody saw.
inline double number_of(const farlands::ui::Row& row, const farlands::ui::Value& value) {
    switch (row.kind) {
        case farlands::ui::RowKind::kToggle: return value.flag ? 1.0 : 0.0;
        case farlands::ui::RowKind::kSlider: return value.number;
        case farlands::ui::RowKind::kChoice: return static_cast<double>(value.choice);
        case farlands::ui::RowKind::kColour:
            // The red channel stands for the colour here; a caller that wants all four
            // reads the schema row itself.
            return static_cast<double>(value.colour.r);
        case farlands::ui::RowKind::kAction: break;
    }
    return std::numeric_limits<double>::quiet_NaN();
}

// "12", "0.25" -- the control's value as the page would print it.
inline std::string number_text(const farlands::ui::Row& row, double value) {
    char buffer[32] = {};
    if (row.step >= 1.0 || row.step == 0.0) {
        std::snprintf(buffer, sizeof(buffer), "%.0f", value);
    } else {
        // Two decimals, whole numbers included: the game prints `Outline Thickness: 0.35` and
        // `Outline Opacity: 1.00` from `String::num(value, 2)`, and a trimmed `1.0` beside it
        // was one screen printing a value the other does not.
        std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    }
    return std::string(buffer);
}

// The rows V1 has a knob for that the game does not: the driver's own. Everything else is
// the game's page, read from `src/ui/settings_table.hpp`, so a row is listed once and no
// setting becomes V1's second copy. A row here is honoured by `vk_menu_apply.cpp`:
//   frustum_culling -> the device's own switch (the A/B pair for the draw count)
//   far_field       -> the LOD ring beyond the loaded world, built on first use
//   noisy_blocks    -> the Shaders menu's grain, the block makers' 0..100 scale
//   look_sensitivity -> the mouse's rate of turn (core/look.hpp, the game's own range)
inline constexpr farlands::ui::Row kVulkanRows[] = {
    {"frustum_culling", "Frustum Culling", farlands::ui::RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0,
     true},
    {"far_field", "Far Field", farlands::ui::RowKind::kToggle},
    {"noisy_blocks", "Noisy Blocks", farlands::ui::RowKind::kSlider, 0.0, 100.0, 1.0, 0, 0, 25.0},
    // The game's own range, step and default (player_controller's ADD_PROPERTY range and
    // sensitivity_). It is V1's row rather than a row in the game's table, because the game's
    // Controls page mirrors its node and this is the driver's number, not the node's.
    {"look_sensitivity", "Look Sensitivity", farlands::ui::RowKind::kSlider, 0.001, 0.01, 0.001, 0,
     0, 0.003},
    // The way out. Escape used to quit the program from the frame loop; with a captured cursor
    // it closes the top screen instead, so the quit needs a home and this is it: a button,
    // pressed with Enter (`Menu::activate`). The game's own Controls page has no such row --
    // Godot's window does -- which is why it lives on V1's category and not in the table.
    {"quit", "Quit", farlands::ui::RowKind::kAction},
};

// The nine hotbar keys are V1's own -- the game reads its digits in code and binds nothing to
// them -- so they are on V1's `Vulkan` category rather than in the game's Controls list.
inline constexpr farlands::ui::Row kHotbarRows[] = {
    {"bind_hotbar_1", "Hotbar 1", farlands::ui::RowKind::kAction},
    {"bind_hotbar_2", "Hotbar 2", farlands::ui::RowKind::kAction},
    {"bind_hotbar_3", "Hotbar 3", farlands::ui::RowKind::kAction},
    {"bind_hotbar_4", "Hotbar 4", farlands::ui::RowKind::kAction},
    {"bind_hotbar_5", "Hotbar 5", farlands::ui::RowKind::kAction},
    {"bind_hotbar_6", "Hotbar 6", farlands::ui::RowKind::kAction},
    {"bind_hotbar_7", "Hotbar 7", farlands::ui::RowKind::kAction},
    {"bind_hotbar_8", "Hotbar 8", farlands::ui::RowKind::kAction},
    {"bind_hotbar_9", "Hotbar 9", farlands::ui::RowKind::kAction},
};

inline constexpr farlands::ui::Section kHotbarSections[] = {
    {"V1: Hotbar", "vulkan", kHotbarRows, sizeof(kHotbarRows) / sizeof(kHotbarRows[0])},
};

inline constexpr farlands::ui::Section kVulkanSections[] = {
    {"V1: Vulkan", "vulkan", kVulkanRows, sizeof(kVulkanRows) / sizeof(kVulkanRows[0])},
};

// The pause column: the game's own five entries, in its order (`build_pause_page`), and no
// sixth. V1 used to add a Quit here; the way out is the Quit row on the `Vulkan` settings
// category, so the column is the game's. Each entry is a button, and the action it names is
// handed back to the driver (`take_pause_action`) rather than performed here -- the HUD owns the
// screens and the window, the menu owns only the list.
inline constexpr farlands::ui::Row kPauseRows[] = {
    {"pause_resume", "Resume", farlands::ui::RowKind::kAction},
    {"pause_settings", "Settings", farlands::ui::RowKind::kAction},
    {"pause_shaders", "Shaders", farlands::ui::RowKind::kAction},
    {"pause_controls", "Controls", farlands::ui::RowKind::kAction},
    {"pause_tools", "Tools", farlands::ui::RowKind::kAction},
};

inline constexpr int32_t kPauseRowCount =
    static_cast<int32_t>(sizeof(kPauseRows) / sizeof(kPauseRows[0]));

[[nodiscard]] inline Menu::PauseAction pause_action_of(std::string_view key) {
    if (key == "pause_resume") return Menu::PauseAction::kResume;
    if (key == "pause_settings") return Menu::PauseAction::kSettings;
    if (key == "pause_shaders") return Menu::PauseAction::kShaders;
    if (key == "pause_controls") return Menu::PauseAction::kControls;
    if (key == "pause_tools") return Menu::PauseAction::kTools;
    if (key == "pause_quit") return Menu::PauseAction::kQuit;
    return Menu::PauseAction::kNone;
}

// The pages, in the order `[` and `]` walk. Page 0 is the merged Settings page; this array is
// every page after it except the runtime Shaders page, which is appended when the file loads.
//
// One page follows it: the game's own Controls page. Its rows are the game's table
// (`kControlSections`), whose keys are the action names themselves, so a row's value is the live
// binding and its undo is that action's default. V1 used to carry a second, hand-written copy of
// the same list; the table says everything that copy said, so the copy is gone.
using farlands::ui::table::kPages;
using farlands::ui::table::Page;

// The Settings page's categories: the game's six, then V1's own. The last is labelled
// `Vulkan` so no heading pretends to be the game's, and so its rail button -- which the game
// sizes from its own longest title, `Advanced Rendering` -- fits the same width.
inline constexpr const farlands::ui::Section* kVulkanParts[] = {&kVulkanSections[0],
                                                                &kHotbarSections[0]};
inline constexpr farlands::ui::categories::Category kSettingsCategories[] = {
    farlands::ui::categories::kCategories[0],
    farlands::ui::categories::kCategories[1],
    farlands::ui::categories::kCategories[2],
    farlands::ui::categories::kCategories[3],
    farlands::ui::categories::kCategories[4],
    farlands::ui::categories::kCategories[5],
    {"Vulkan", kVulkanParts, 2},
};

inline constexpr int32_t kSettingsCategoryCount =
    static_cast<int32_t>(sizeof(kSettingsCategories) / sizeof(kSettingsCategories[0]));

inline constexpr int32_t kSettingsRowCount =
    farlands::ui::categories::row_count(kSettingsCategories, sizeof(kSettingsCategories) /
                                                               sizeof(kSettingsCategories[0]));

// The static pages after Settings: the game's Controls (it has its own page in the game) and
// V1's bindings. `V1 Controls` and not `Controls`: two pages with one title are two pages a
// player cannot tell apart.
inline constexpr Page kMenuPages[] = {kPages[4]};

inline constexpr int32_t kMenuPageCount =
    static_cast<int32_t>(sizeof(kMenuPages) / sizeof(kMenuPages[0]));

inline constexpr int32_t kSettingsPage = 0;
inline constexpr int32_t kControlsPage = 1;
inline constexpr int32_t kShadersPage = 1 + kMenuPageCount;

inline const farlands::ui::Row* menu_row_at(int32_t page, int32_t index) {
    if (page == kSettingsPage) {
        return farlands::ui::categories::row_at(kSettingsCategories, kSettingsCategoryCount,
                                                index);
    }
    const int32_t which = page - 1;
    if (which < 0 || which >= kMenuPageCount || index < 0) {
        return nullptr;
    }
    return farlands::ui::table::page_row(kMenuPages[which], static_cast<size_t>(index));
}

inline int32_t menu_row_count(int32_t page) {
    if (page == kSettingsPage) return kSettingsRowCount;
    const int32_t which = page - 1;
    if (which < 0 || which >= kMenuPageCount) {
        return 0;
    }
    return static_cast<int32_t>(farlands::ui::table::page_row_count(kMenuPages[which]));
}

// Where a page's first row sits in `values_`: the pages hold one contiguous run each, so
// the offset is the sum of the pages before it.
inline int32_t page_first_value(int32_t page) {
    int32_t first = 0;
    for (int32_t i = 0; i < page; ++i) {
        first += menu_row_count(i);
    }
    return first;
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MENU_INTERNAL_HPP
