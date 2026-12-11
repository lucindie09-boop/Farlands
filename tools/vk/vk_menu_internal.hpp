#ifndef FARLANDS_VK_MENU_INTERNAL_HPP
#define FARLANDS_VK_MENU_INTERNAL_HPP

// What the menu's files share: the panel's numbers in atlas units, its two colours, the row
// pages the screen walks, and the one conversion from a row's `Value` to the number a knob
// takes.
//
// `inline` because more than one translation unit reads them; a `const` in an anonymous
// namespace would be a second copy in each file, which is the thing this tree avoids.
//
// Split out of `vk_menu.cpp` at the line cap: that file owns the screen's state machine, this
// header owns the tables it reads.

#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_menu.hpp"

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

// The panel is the inventory's: the same 218 x 207 atlas, three quarters of the window's
// height, centred. Two screens that belong to the same game should not be two sizes.
inline constexpr float kPanelUnitsW = hud_detail::kPanelUnitsW;
inline constexpr float kPanelUnitsH = hud_detail::kPanelUnitsH;

// The list's own numbers, in atlas units: a heading, then per section a title and a line
// a row.
inline constexpr float kHeadingY = 8.0f;
inline constexpr float kFirstSectionY = 34.0f;
inline constexpr float kSectionTitleAdvance = 20.0f;
inline constexpr float kRowAdvance = 17.0f;
inline constexpr float kSectionGap = 12.0f;
inline constexpr float kRowInset = 6.0f;
inline constexpr float kTextInset = 12.0f;
// The body is the page between the heading band and the footer: its first row's top and the
// footer band's top, both in atlas units from the panel's top edge.
inline constexpr float kBodyTopUnits = kFirstSectionY - (kRowAdvance - 14.0f) * 0.5f;
inline constexpr float kBodyBottomUnits = kPanelUnitsH - 22.0f;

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
    // Godot's window does -- which is why it lives on V1's page and not in the table.
    {"quit", "Quit", farlands::ui::RowKind::kAction},
};

// The bindable actions, one button a row: the page the player rebinds on. A binding row's key is
// `bind_<action>`, which is how the HUD tells "arm this" from "press this" -- both are buttons.
// Reset All is here rather than on the game's Controls page because it resets V1's bindings, not
// the game's node's.
inline constexpr farlands::ui::Row kBindRows[] = {
    {"bind_move_forward", "Move Forward", farlands::ui::RowKind::kAction},
    {"bind_move_back", "Move Back", farlands::ui::RowKind::kAction},
    {"bind_move_left", "Move Left", farlands::ui::RowKind::kAction},
    {"bind_move_right", "Move Right", farlands::ui::RowKind::kAction},
    {"bind_jump", "Jump", farlands::ui::RowKind::kAction},
    {"bind_sprint", "Sprint", farlands::ui::RowKind::kAction},
    {"bind_sneak", "Sneak", farlands::ui::RowKind::kAction},
    {"bind_mouse_click_left", "Break / Attack", farlands::ui::RowKind::kAction},
    {"bind_mouse_click_right", "Place / Use", farlands::ui::RowKind::kAction},
    {"bind_fly_toggle", "Toggle Flight", farlands::ui::RowKind::kAction},
    {"bind_toggle_inventory", "Inventory", farlands::ui::RowKind::kAction},
    {"bind_drop_item", "Drop Item", farlands::ui::RowKind::kAction},
    {"bind_toggle_chat", "Chat", farlands::ui::RowKind::kAction},
    {"bind_toggle_third_person", "Third Person", farlands::ui::RowKind::kAction},
    // V1's own slots: the game reads its digits in code, so these nine are the only rows here
    // with no game action behind them.
    {"bind_hotbar_1", "Hotbar 1", farlands::ui::RowKind::kAction},
    {"bind_hotbar_2", "Hotbar 2", farlands::ui::RowKind::kAction},
    {"bind_hotbar_3", "Hotbar 3", farlands::ui::RowKind::kAction},
    {"bind_hotbar_4", "Hotbar 4", farlands::ui::RowKind::kAction},
    {"bind_hotbar_5", "Hotbar 5", farlands::ui::RowKind::kAction},
    {"bind_hotbar_6", "Hotbar 6", farlands::ui::RowKind::kAction},
    {"bind_hotbar_7", "Hotbar 7", farlands::ui::RowKind::kAction},
    {"bind_hotbar_8", "Hotbar 8", farlands::ui::RowKind::kAction},
    {"bind_hotbar_9", "Hotbar 9", farlands::ui::RowKind::kAction},
    {"reset_bindings", "Reset All Bindings", farlands::ui::RowKind::kAction},
};

inline constexpr farlands::ui::Section kBindSections[] = {
    {"Controls", "controls", kBindRows, sizeof(kBindRows) / sizeof(kBindRows[0])},
};

inline constexpr farlands::ui::Section kVulkanSections[] = {
    {"Vulkan", "vulkan", kVulkanRows, sizeof(kVulkanRows) / sizeof(kVulkanRows[0])},
};

// The pause column: the game's own five entries, in its order. Each is a button, and the
// action it names is handed back to the driver (`take_pause_action`) rather than performed
// here -- the HUD owns the screens and the window, the menu owns only the list.
inline constexpr farlands::ui::Row kPauseRows[] = {
    {"pause_resume", "Resume", farlands::ui::RowKind::kAction},
    {"pause_settings", "Settings", farlands::ui::RowKind::kAction},
    {"pause_shaders", "Shaders", farlands::ui::RowKind::kAction},
    {"pause_controls", "Controls", farlands::ui::RowKind::kAction},
    {"pause_tools", "Tools", farlands::ui::RowKind::kAction},
    {"pause_quit", "Quit", farlands::ui::RowKind::kAction},
};

inline constexpr int32_t kPauseRowCount =
    static_cast<int32_t>(sizeof(kPauseRows) / sizeof(kPauseRows[0]));

// The page a pause action opens: the game's Settings lands on General (page 0), Shaders on
// the sky/shaders page, Controls on V1's own bindings page. Named here so the indices are
// not four numbers scattered through the screen.
inline constexpr int32_t kGeneralPage = 0;
inline constexpr int32_t kShadersPage = 1;
inline constexpr int32_t kControlsPage = 7;

[[nodiscard]] inline Menu::PauseAction pause_action_of(std::string_view key) {
    if (key == "pause_resume") return Menu::PauseAction::kResume;
    if (key == "pause_settings") return Menu::PauseAction::kSettings;
    if (key == "pause_shaders") return Menu::PauseAction::kShaders;
    if (key == "pause_controls") return Menu::PauseAction::kControls;
    if (key == "pause_tools") return Menu::PauseAction::kTools;
    if (key == "pause_quit") return Menu::PauseAction::kQuit;
    return Menu::PauseAction::kNone;
}

// The pages, in the order `[` and `]` walk: the game's, then the driver's. `Page` and the
// helpers that walk a page are in `ui/settings_table.hpp`, shared with any other client.
using farlands::ui::table::kPages;
using farlands::ui::table::Page;

// `V1 Controls` and not `Controls`: the game's own table already has a page of that name, and two
// pages with one title are two pages a player cannot tell apart.
inline constexpr Page kMenuPages[] = {
    kPages[0], kPages[1], kPages[2], kPages[3], kPages[4], kPages[5],
    {"Vulkan", kVulkanSections, sizeof(kVulkanSections) / sizeof(kVulkanSections[0])},
    {"V1 Controls", kBindSections, sizeof(kBindSections) / sizeof(kBindSections[0])},
};

inline constexpr int32_t kMenuPageCount =
    static_cast<int32_t>(sizeof(kMenuPages) / sizeof(kMenuPages[0]));

inline const farlands::ui::Row* menu_row_at(int32_t page, int32_t index) {
    if (page < 0 || page >= kMenuPageCount || index < 0) {
        return nullptr;
    }
    return farlands::ui::table::page_row(kMenuPages[page], static_cast<size_t>(index));
}

inline int32_t menu_row_count(int32_t page) {
    if (page < 0 || page >= kMenuPageCount) {
        return 0;
    }
    return static_cast<int32_t>(farlands::ui::table::page_row_count(kMenuPages[page]));
}

// Where a page's first row sits in `values_`: the pages hold one contiguous run each, so
// the offset is the sum of the pages before it.
inline int32_t page_first_value(int32_t page) {
    int32_t first = 0;
    for (int32_t i = 0; i < page && i < kMenuPageCount; ++i) {
        first += menu_row_count(i);
    }
    return first;
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MENU_INTERNAL_HPP
