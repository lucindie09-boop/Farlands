#pragma once

// The Controls page, the Crosshair section and the Block Outline section, as data.
//
// Every row here exists in `src/godot_bindings` today as a widget built inside an
// `Array`: the label, the control, the undo callback and the range all live in one
// expression, so nothing outside that file can list what the game's settings are. These
// three tables are the same rows with the widget taken out, so a caller that is not Godot
// can draw them, read them and store them.
//
// The address of a row is `Section::cfg_section` + `/` + `Row::key` -- `cfg_path` builds
// it, and it is what settings.cfg writes. The crosshair and the block outline both store
// under `gui`, which is why their two sections share one cfg section and their keys must
// stay distinct from each other (they are).
//
// Defaults are the reset targets in `SettingsMenu::SettingsMenu()`; ranges and steps are
// the ones the builder passes to `make_toggle`, `make_color`, `make_spin`,
// `make_toggle_outline`, `make_color_outline` and `make_spin_outline`.
//
// Written in field order: key, label, kind, min_value, max_value, step, options,
// default_choice, default_number, default_flag, default_colour.

#include "ui/settings_schema.hpp"

namespace farlands::ui::table {

// ---------------------------------------------------------------------------
// Controls -- src/godot_bindings/settings_menu_controls.cpp,
//             SettingsMenu::build_controls_sections()
// ---------------------------------------------------------------------------

// One row per rebindable action, in the page's own order (`kControlBindings[]` in
// settings_menu.cpp). Each is a button that arms capture, and the value it stores is the
// action's event list -- "k:<keycode>:<physical>" or "m:<button>" -- which is not a
// number, a choice or a colour, so the row is an action here and the binding itself has to
// be carried beside the table (a `RowKind` for it does not exist yet). The label's
// second half is what the page then prints is the live binding, not the default.
inline constexpr Row kControlRows[] = {
    // Clicking arms capture; the next key or mouse button replaces this action's events.
    {"move_forward", "Walk Forward", RowKind::kAction},
    {"move_back", "Walk Back", RowKind::kAction},
    {"move_left", "Strafe Left", RowKind::kAction},
    {"move_right", "Strafe Right", RowKind::kAction},
    {"jump", "Jump", RowKind::kAction},
    // Shift on the default bindings, which is why the sprint key is looked at in the
    // movement code rather than bound to a second action.
    {"sprint", "Sprint", RowKind::kAction},
    {"sneak", "Sneak", RowKind::kAction},
    {"mouse_click_left", "Break / Attack", RowKind::kAction},
    {"mouse_click_right", "Place / Use", RowKind::kAction},
    {"fly_toggle", "Toggle Flight", RowKind::kAction},
    {"toggle_inventory", "Inventory", RowKind::kAction},
    // The label says Ctrl drops the whole stack, so the modifier is a rule of the action
    // and not a second binding.
    {"drop_item", "Drop Item (Ctrl: whole stack)", RowKind::kAction},
    {"toggle_chat", "Chat", RowKind::kAction},
    {"toggle_third_person", "Third Person", RowKind::kAction},
    // The page's last row: Restore every binding at once. It has no stored value of its
    // own -- `reset_all_controls` writes each action's key back to its project default --
    // so its key is here only so the row has one.
    {"reset_all", "Reset All", RowKind::kAction},
};

inline constexpr Section kControlSections[] = {
    {"Key Binds", "controls", kControlRows, sizeof(kControlRows) / sizeof(kControlRows[0])},
};

// ---------------------------------------------------------------------------
// Crosshair -- src/godot_bindings/settings_menu_pages_sections.cpp,
//              SettingsMenu::build_crosshair_sections()
// ---------------------------------------------------------------------------

// The page builds two lists, the cross's rows and the dot's, and interleaves them
// (`interleave(cross_rows, dot_rows)`), so the screen alternates the two shapes. A table
// cannot alternate inside one section, so the cross's rows come first and the dot's after
// it; a caller that wants the page's order interleaves the two halves of this array.
inline constexpr Row kCrosshairRows[] = {
    // The cross's own switch. Every row below it down to the contrast toggle reads dim
    // while this is off (`cross_needs`), because each one changes a shape nothing draws.
    {"cross_enabled", "Show Cross", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, true},
    {"cross_color", "Cross Colour", RowKind::kColour, 0.0, 0.0, 0.0, 0, 0, 0.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}},
    // A spin box on the page, not a slider: the same range and step, typed rather than
    // dragged.
    {"cross_length", "Cross Length", RowKind::kSlider, 0.0, 40.0, 1.0, 0, 0, 9.0},
    {"cross_thickness", "Cross Thickness", RowKind::kSlider, 0.0, 10.0, 0.5, 0, 0, 2.0},
    {"cross_opacity", "Cross Opacity", RowKind::kSlider, 0.0, 1.0, 0.05, 0, 0, 1.0},
    {"cross_spacing", "Cross Spacing", RowKind::kSlider, 0.0, 10.0, 0.5, 0, 0, 0.0},
    {"cross_rotation", "Cross Rotation", RowKind::kSlider, 0.0, 360.0, 1.0, 0, 0, 0.0},
    {"top_line_enabled", "Cross Top Line", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, true},
    // Dynamic contrast, drawn against whatever is behind the reticle.
    {"cross_contrast", "Cross Dynamic Contrast", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0,
     true},
    // The dot: off by default, so the reticle is the cross alone until it is asked for.
    {"dot_enabled", "Show Dot", RowKind::kToggle},
    {"dot_color", "Dot Colour", RowKind::kColour, 0.0, 0.0, 0.0, 0, 0, 0.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}},
    {"dot_size", "Dot Size", RowKind::kSlider, 0.0, 40.0, 1.0, 0, 0, 3.0},
    {"dot_opacity", "Dot Opacity", RowKind::kSlider, 0.0, 1.0, 0.05, 0, 0, 1.0},
    // A square dot turns in quarter steps, so 45 degrees is the whole range.
    {"dot_rotation", "Dot Rotation", RowKind::kSlider, 0.0, 45.0, 1.0, 0, 0, 0.0},
    // Whether the dot keeps its distance from the cross when they would overlap.
    {"cross_dot_collision", "Dot Collision", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, true},
    {"dot_contrast", "Dot Dynamic Contrast", RowKind::kToggle},
};

inline constexpr Section kCrosshairSections[] = {
    {"Crosshair", "gui", kCrosshairRows, sizeof(kCrosshairRows) / sizeof(kCrosshairRows[0])},
};

// ---------------------------------------------------------------------------
// Block outline -- src/godot_bindings/settings_menu_pages_sections.cpp,
//                  SettingsMenu::build_block_outline_sections()
// ---------------------------------------------------------------------------

// The outline's rows and the overlay's are two lists the page interleaves, the same way
// the crosshair's are: the eight outline rows come first here, then the seven overlay
// rows. `outline_enabled` dims the outline's own look and its pulse, `fill_enabled` the
// overlay's, and the pulse rows need both their own switch and their parent's.
// `reach_distance` is not a row: it is the reach the player has, stored beside these in
// the same `gui` section and reset by the game rather than by the page.
inline constexpr Row kOutlineRows[] = {
    {"outline_enabled", "Show Outline", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, true},
    {"outline_color", "Outline Colour", RowKind::kColour, 0.0, 0.0, 0.0, 0, 0, 0.0, false,
     farlands::Color{0.0f, 0.0f, 0.0f, 1.0f}},
    // In blocks, so 0.99 is just under a whole one: the line stays inside the cell.
    {"outline_thickness", "Outline Thickness", RowKind::kSlider, 0.0, 0.99, 0.01, 0, 0, 0.1},
    {"outline_opacity", "Outline Opacity", RowKind::kSlider, 0.0, 1.0, 0.05, 0, 0, 1.0},
    {"outline_pulse_enabled", "Outline Pulse", RowKind::kToggle},
    // Cycles a second: 0.5 is a slow breath, 10 is a flicker.
    {"outline_pulse_speed", "Outline Pulse Speed", RowKind::kSlider, 0.5, 10.0, 0.5, 0, 0, 2.0},
    {"outline_pulse_min_opacity", "Outline Pulse Min", RowKind::kSlider, 0.0, 1.0, 0.05, 0, 0, 0.3},
    {"outline_pulse_max_opacity", "Outline Pulse Max", RowKind::kSlider, 0.0, 1.0, 0.05, 0, 0, 1.0},
    // The overlay: the cell's faces tinted, off by default.
    {"fill_enabled", "Show Overlay", RowKind::kToggle},
    {"fill_color", "Overlay Colour", RowKind::kColour, 0.0, 0.0, 0.0, 0, 0, 0.0, false,
     farlands::Color{0.0f, 0.0f, 0.0f, 1.0f}},
    {"fill_opacity", "Overlay Opacity", RowKind::kSlider, 0.0, 1.0, 0.05, 0, 0, 0.3},
    {"fill_pulse_enabled", "Overlay Pulse", RowKind::kToggle},
    {"fill_pulse_speed", "Overlay Pulse Speed", RowKind::kSlider, 0.5, 10.0, 0.5, 0, 0, 2.0},
    {"fill_pulse_min_opacity", "Overlay Pulse Min", RowKind::kSlider, 0.0, 1.0, 0.05, 0, 0, 0.1},
    {"fill_pulse_max_opacity", "Overlay Pulse Max", RowKind::kSlider, 0.0, 1.0, 0.05, 0, 0, 0.5},
};

inline constexpr Section kOutlineSections[] = {
    {"Block Outline", "gui", kOutlineRows, sizeof(kOutlineRows) / sizeof(kOutlineRows[0])},
};

} // namespace farlands::ui::table
