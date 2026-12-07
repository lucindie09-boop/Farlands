// The settings menu's pages: the pause column, the settings page (both the flat
// one and the card preview), the tools page, the controls page, and the
// crosshair and block-outline sections. Every page is built on demand and cached
// by `build_page`; nothing here owns state of its own.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/crosshair_preview.hpp"
#include "godot_bindings/settings_menu_internal.hpp"
#include "godot_bindings/tool_loader.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <cmath>

using namespace godot;

namespace {

Control* as_control(const Variant& value) {
    Object* object = value;
    return Object::cast_to<Control>(object);
}

}  // namespace

Array SettingsMenu::menu_row(const String& label, const Variant& control, const Variant& undo) {
    Array row;
    row.append(label);
    row.append(control);
    row.append(undo);
    return row;
}

Array SettingsMenu::action_row(const String& label, const Callable& action) {
    Array row;
    row.append(label);
    row.append(action);
    return row;
}

Array SettingsMenu::span_row(const Variant& control) {
    Array row;
    row.append(String(""));
    row.append(control);
    row.append(Variant());
    row.append(String("span"));
    return row;
}

// The page keys the pause column and the tools page open.
void SettingsMenu::show_page_pause() { show_page("pause"); }
void SettingsMenu::show_page_settings() { show_page("settings"); }
void SettingsMenu::show_page_shaders() { show_page("shaders"); }
void SettingsMenu::show_page_controls() { show_page("controls"); }
void SettingsMenu::show_page_tools() { show_page("tools"); }
void SettingsMenu::show_page_skin_maker() { show_page("skin_maker"); }
void SettingsMenu::show_page_block_maker() { show_page("block_maker"); }
void SettingsMenu::on_spawn_goblin() { spawn_mob("goblin"); }
void SettingsMenu::on_spawn_zombie() { spawn_mob("zombie"); }

// The pause menu is the reference's in-game menu: its buttons stand on their own
// over the dimmed world. Nothing here is a page of settings, so none of the
// settings chrome belongs on it -- no title band, no content box, no footer.
Control* SettingsMenu::build_pause_page() {
    const double u = ui_scale();
    Control* page = memnew(Control);
    page->set_anchors_preset(Control::PRESET_FULL_RECT);
    page->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);

    // Resume, then the pages: Settings and Shaders are how the game looks and
    // behaves, Controls and Tools are how it is driven and what it is built with.
    const int32_t count = 5;
    VBoxContainer* column = memnew(VBoxContainer);
    // The column is exactly as tall as the buttons it holds, so adding a page is
    // one more entry above and nothing else.
    const double col_w = kUnitButtonW * u;
    const double col_h =
        (kUnitButtonH * static_cast<double>(count) + kUnitGap * static_cast<double>(count - 1)) * u;
    column->set_anchor(SIDE_LEFT, 0.5);
    column->set_anchor(SIDE_RIGHT, 0.5);
    column->set_anchor(SIDE_TOP, 0.5);
    column->set_anchor(SIDE_BOTTOM, 0.5);
    column->set_offset(SIDE_LEFT, -col_w * 0.5);
    column->set_offset(SIDE_RIGHT, col_w * 0.5);
    column->set_offset(SIDE_TOP, -col_h * 0.5);
    column->set_offset(SIDE_BOTTOM, col_h * 0.5);
    column->add_theme_constant_override("separation", static_cast<int32_t>(kUnitGap * u));
    column->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);

    const char* labels[count] = {"Resume", "Settings", "Shaders", "Controls", "Tools"};
    Callable actions[count] = {
        callable_mp(this, &SettingsMenu::close),
        callable_mp(this, &SettingsMenu::show_page_settings),
        callable_mp(this, &SettingsMenu::show_page_shaders),
        callable_mp(this, &SettingsMenu::show_page_controls),
        callable_mp(this, &SettingsMenu::show_page_tools),
    };
    for (int32_t i = 0; i < count; ++i) {
        Button* button = make_widget_button(String(labels[i]));
        button->connect("pressed", actions[i]);
        column->add_child(button);
    }
    page->add_child(column);
    return page;
}

// The six areas of the settings page, in the page's order, each as the one
// category section the merged page builds for it, with the line the card page
// shows under its name. Both shapes take the areas from here, so a card and the
// page's own category heading cannot disagree about what an area holds.
Array SettingsMenu::settings_areas() {
    Array sections;
    sections.append_array(category("General", build_general_sections(),
                                   "Interface scale and performance."));
    sections.append_array(category("Block Outline", build_block_outline_sections(),
                                   "The box drawn on the block you aim at."));
    sections.append_array(
        category("Crosshair", build_crosshair_sections(), "The screen's cross, its dot and its lines."));
    sections.append_array(category("Sky", build_sky_sections(),
                                   "The sky's colours, its clouds and the god rays."));
    // Render before Advanced Rendering: the detail ladder and the far field moved
    // onto the lighting area, and an area that holds the most far-reaching
    // settings is the one the page should end on.
    sections.append_array(
        category("Render", build_render_sections(), "Fog, antialiasing, mipmaps and texture options."));
    sections.append_array(category("Advanced Rendering", build_lighting_sections(),
                                   "Ground light, ambient occlusion, image tone and the level-of-detail "
                                   "ladder."));
    return sections;
}

// Escape opens straight into the settings: the general options sit on this one
// scrolling page under their category titles. Controls and Tools each have their
// own page, reached from their own buttons on the pause menu.
//
// FARLANDS_SETTINGS_RAIL=1 (or `-- --settings-cards`, or the rail preview's own
// `-- --settings-rail`) opens the card page instead: one bordered card per area,
// its name with a line saying what it holds, and a single column of rows whose
// label and value stand apart from the control. Unset, and this page is exactly
// as it was.
Control* SettingsMenu::build_settings_page() {
    if (preview_page()) {
        return build_card_settings_page();
    }
    Array actions;
    actions.append(action_row("Back", callable_mp(this, &SettingsMenu::show_page_pause)));
    actions.append(action_row("Done", callable_mp(this, &SettingsMenu::close)));
    return build_scrolling_page("Settings", settings_areas(), actions, kUnitOptionW, 2,
                                Color(0, 0, 0, 0), false, true);
}

// The card page: the same six areas, one card each, one column of rows.
Control* SettingsMenu::build_card_settings_page() {
    Array actions;
    actions.append(action_row("Back", callable_mp(this, &SettingsMenu::show_page_pause)));
    actions.append(action_row("Done", callable_mp(this, &SettingsMenu::close)));
    return build_scrolling_page("Settings", settings_areas(), actions, kUnitOptionW, 1,
                                Color(0, 0, 0, 0), true, true);
}

// Tools is its own page on the pause menu: the two editors and the texture lab
// are not settings, so they are not on the settings list.
Control* SettingsMenu::build_tools_page() {
    Button* skin_btn = make_widget_button("Skin Maker");
    skin_btn->connect("pressed", callable_mp(this, &SettingsMenu::show_page_skin_maker));
    Button* block_btn = make_widget_button("Block Maker");
    block_btn->connect("pressed", callable_mp(this, &SettingsMenu::show_page_block_maker));
    Button* lab_btn = make_widget_button("Liquid Texture Lab");
    lab_btn->connect("pressed", callable_mp(this, &SettingsMenu::open_liquid_lab));
    Button* goblin_btn = make_widget_button("Spawn Goblin");
    goblin_btn->connect("pressed", callable_mp(this, &SettingsMenu::on_spawn_goblin));
    Button* zombie_btn = make_widget_button("Spawn Zombie");
    zombie_btn->connect("pressed", callable_mp(this, &SettingsMenu::on_spawn_zombie));

    Array rows;
    rows.append(menu_row("", as_variant(skin_btn), Variant()));
    rows.append(menu_row("", as_variant(block_btn), Variant()));
    rows.append(menu_row("", as_variant(lab_btn), Variant()));
    rows.append(menu_row("", as_variant(goblin_btn), Variant()));
    rows.append(menu_row("", as_variant(zombie_btn), Variant()));
    Array section;
    section.append(String(""));
    section.append(rows);
    Array sections;
    sections.append(section);

    Array actions;
    actions.append(action_row("Back", callable_mp(this, &SettingsMenu::show_page_pause)));
    actions.append(action_row("Done", callable_mp(this, &SettingsMenu::close)));
    return build_scrolling_page("Tools", sections, actions, kUnitButtonW, 1, Color(0, 0, 0, 0));
}

// A mob appears on whatever block the crosshair was on, so it is placed by the
// tool rather than by this page's own state: the menu closes first (the world is
// what the button is about), then the loader's tool is asked to spawn the mob the
// button named. The tool is the same one for every mob -- what differs is the
// name handed to it.
// The lab is not a page of this menu: it is its own overlay, which ToolLoader
// makes on first use. So the menu closes first (the lab takes the mouse for its
// panel when it opens) and the loader is asked for it by name.
// Flatten an area's sections into one category heading followed by its rows. A
// section whose third element is a Dictionary instead of "category" carries that
// area's export/import codec: it contributes no rows of its own, it only hands
// the codec to the heading's icons.
Array SettingsMenu::category(const String& title, const Array& grouped, const String& blurb) {
    Array rows;
    Dictionary codec;
    for (int64_t i = 0; i < grouped.size(); ++i) {
        const Array section = grouped[i];
        if (section.size() > 2 && section[2].get_type() == Variant::DICTIONARY) {
            codec = section[2];
        }
        rows.append_array(static_cast<Array>(section[1]));
    }
    // The fifth element is the line the card page prints under the area's name: a
    // section that does not carry one simply has no card under its heading.
    Array row;
    row.append(title);
    row.append(rows);
    row.append(String("category"));
    row.append(codec);
    row.append(blurb);
    Array result;
    result.append(row);
    return result;
}

// Zip two row lists into one grid's worth of rows so the first list reads as the
// left column and the second as the right: the grid fills row-major, so
// head-to-tail would alternate them instead.
Array SettingsMenu::interleave(const Array& left, const Array& right) {
    Array rows;
    const int64_t count = left.size() > right.size() ? left.size() : right.size();
    for (int64_t i = 0; i < count; ++i) {
        if (i < left.size()) {
            rows.append(left[i]);
        }
        if (i < right.size()) {
            rows.append(right[i]);
        }
    }
    return rows;
}

// Controls has its own page, entered from the pause menu: one row per rebindable
// action, the conflict hint at the end, Reset All below the rows it resets.
Control* SettingsMenu::build_controls_page() {
    Array sections;
    sections.append_array(category("Controls", build_controls_sections()));
    Array actions;
    actions.append(action_row("Back", callable_mp(this, &SettingsMenu::show_page_pause)));
    actions.append(action_row("Done", callable_mp(this, &SettingsMenu::close)));
    return build_scrolling_page("Controls", sections, actions, kUnitOptionW + 20.0, 2,
                                Color(0, 0, 0, 0));
}

