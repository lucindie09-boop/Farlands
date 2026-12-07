// The two maker pages: the skin maker and the block maker. Each is one page of
// the settings menu, anchored rather than packed, because it is a canvas around
// a 3D preview, not a list of rows: a colour wheel top-left, the preview in the
// middle, and the tools in a column on the right.
//
// The previews and the sidecars belong to their own files (the galleries' is
// settings_menu_maker_gallery.cpp, the block gallery's settings_menu_maker_blocks.cpp);
// what is here is the page each one is handed to, and the wiring that turns its
// controls into calls on the native preview node.

#include "godot_bindings/settings_menu.hpp"

#include "godot_bindings/block_preview.hpp"
#include "godot_bindings/settings_menu_internal.hpp"
#include "godot_bindings/skin_preview.hpp"

#include <godot_cpp/classes/box_container.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/color_picker.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>

using namespace godot;

namespace {

// The colour wheel's content is drawn at its natural theme size (measured
// 290x478 px) whatever the GUI scale is, so its box is that tall in pixels and
// the hex label goes under its real bottom edge.
constexpr double kPickerHeight = 478.0;
constexpr double kPickerWidth = 340.0;

Control* make_page() {
    Control* page = memnew(Control);
    page->set_anchors_preset(Control::PRESET_FULL_RECT);
    page->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    return page;
}

void style_label(Label* label, double s) {
    label->add_theme_font_override("font", settings_menu_detail::munro_font());
    label->add_theme_font_size_override("font_size", int(SettingsMenu::kUnitFont * s));
}

Label* maker_label(const String& text, double s) {
    Label* label = memnew(Label);
    label->set_text(text);
    style_label(label, s);
    return label;
}

Button* maker_button(const String& node_name, const String& text, double s) {
    Button* button = memnew(Button);
    button->set_name(node_name);
    button->set_text(text);
    button->add_theme_font_override("font", settings_menu_detail::munro_font());
    button->add_theme_font_size_override("font_size", int(SettingsMenu::kUnitFont * s));
    return button;
}

// A right-hand maker control standing on one of the page's tool rows. The rows
// step down from the top-right corner, and the same helper places the save and
// load column that steps up from the bottom-right.
void place_top_right(Control* control, double s, int32_t row) {
    control->set_anchors_preset(Control::PRESET_TOP_RIGHT);
    const double width = SettingsMenu::kUnitButtonW;
    const double margin = SettingsMenu::kUnitMargin;
    control->set_offset(SIDE_LEFT, -(width + margin) * s);
    control->set_offset(SIDE_RIGHT, -margin * s);
    const double top = SettingsMenu::maker_row_top(row, s);
    control->set_offset(SIDE_TOP, top);
    control->set_offset(SIDE_BOTTOM, top + SettingsMenu::kUnitButtonH * s);
}

void place_bottom_right(Control* control, double s, int32_t slot) {
    control->set_anchors_preset(Control::PRESET_BOTTOM_RIGHT);
    const double width = SettingsMenu::kUnitButtonW;
    const double margin = SettingsMenu::kUnitMargin;
    control->set_offset(SIDE_LEFT, -(width + margin) * s);
    control->set_offset(SIDE_RIGHT, -margin * s);
    const double bottom = SettingsMenu::maker_slot(slot, s);
    control->set_offset(SIDE_TOP, bottom - SettingsMenu::kUnitButtonH * s);
    control->set_offset(SIDE_BOTTOM, bottom);
}

// The colour wheel both makers share: full VHS circle, no alpha, no mode row, no
// hex field of its own (the page prints the hex under it). The alpha and hex
// rows are the picker's own children, so they are turned off rather than hidden.
ColorPicker* maker_picker(const String& node_name) {
    ColorPicker* picker = memnew(ColorPicker);
    picker->set_name(node_name);
    picker->set_picker_shape(ColorPicker::SHAPE_VHS_CIRCLE);
    picker->set_edit_alpha(false);
    picker->set_modes_visible(false);
    picker->set_hex_visible(false);
    picker->set_pick_color(Color(1, 1, 1, 1));
    picker->set_anchors_preset(Control::PRESET_TOP_LEFT);
    picker->set_offset(SIDE_LEFT, 20.0);
    picker->set_offset(SIDE_TOP, 20.0);
    picker->set_offset(SIDE_RIGHT, 20.0 + kPickerWidth);
    picker->set_offset(SIDE_BOTTOM, 20.0 + kPickerHeight);
    return picker;
}

// The hex readout under the wheel: the value the picker holds, as the interface
// writes colours everywhere else.
Label* maker_hex(double s) {
    Label* label = memnew(Label);
    label->set_text("#FFFFFF");
    label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
    style_label(label, s);
    label->set_anchors_preset(Control::PRESET_CENTER_TOP);
    label->set_offset(SIDE_LEFT, -120.0);
    label->set_offset(SIDE_RIGHT, 120.0);
    label->set_offset(SIDE_TOP, 60.0 * s + 8.0);
    label->set_offset(SIDE_BOTTOM, 60.0 * s + 8.0 + SettingsMenu::kUnitButtonH * s);
    return label;
}

// "ESC to exit", bottom-left on both pages.
Label* maker_exit_hint(double s) {
    Label* label = memnew(Label);
    label->set_text("ESC to exit");
    label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_LEFT);
    style_label(label, s);
    label->set_anchors_preset(Control::PRESET_BOTTOM_LEFT);
    const double margin = SettingsMenu::kUnitMargin;
    label->set_offset(SIDE_LEFT, margin * s);
    label->set_offset(SIDE_TOP, -(margin + SettingsMenu::kUnitButtonH) * s);
    label->set_offset(SIDE_RIGHT, (margin + 190.0) * s);
    label->set_offset(SIDE_BOTTOM, -margin * s);
    return label;
}

// NOISE is one row of the interface like every other: the word, then the house
// slider with its value on the track. It used to be three boxes in a fixed
// 220-unit HBox; the label is the word's own width now and the track takes the
// rest.
HBoxContainer* maker_noise_row(double s) {
    HBoxContainer* row = memnew(HBoxContainer);
    row->set_name("NoiseRow");
    row->set_alignment(BoxContainer::ALIGNMENT_CENTER);
    row->add_theme_constant_override("separation", int(SettingsMenu::kUnitGap * s));
    row->set_anchors_preset(Control::PRESET_CENTER_BOTTOM);
    row->set_offset(SIDE_LEFT, -130.0 * s);
    row->set_offset(SIDE_RIGHT, 130.0 * s);
    row->set_offset(SIDE_TOP, -(SettingsMenu::kUnitMargin + SettingsMenu::kUnitButtonH) * s);
    row->set_offset(SIDE_BOTTOM, -SettingsMenu::kUnitMargin * s);
    return row;
}

Label* maker_noise_label(double s) {
    Label* label = maker_label("NOISE", s);
    label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
    return label;
}

// A canvas button's label is the mode it switches TO, on the block page's dark
// switch as on the skin page's: one press either way.
String mode_label(bool dark) {
    return dark ? "LIGHT MODE" : "DARK MODE";
}

}  // namespace

Control* SettingsMenu::build_skin_maker_page() {
    const double s = ui_scale();
    Control* page = make_page();

    skin_bg_ = memnew(ColorRect);
    skin_bg_->set_anchors_preset(Control::PRESET_FULL_RECT);
    // The page covers the world, so it is the surface that swallows clicks.
    skin_bg_->set_mouse_filter(Control::MOUSE_FILTER_STOP);
    page->add_child(skin_bg_);

    skin_title_ = make_title("SKIN MAKER");
    skin_title_->set_anchors_preset(Control::PRESET_TOP_WIDE);
    skin_title_->set_offset(SIDE_TOP, 20.0 * s);
    skin_title_->set_offset(SIDE_BOTTOM, 60.0 * s);
    page->add_child(skin_title_);

    skin_picker_ = maker_picker("SkinPicker");
    skin_picker_->connect("color_changed", callable_mp(this, &SettingsMenu::on_skin_color));
    page->add_child(skin_picker_);

    skin_hex_ = maker_hex(s);
    page->add_child(skin_hex_);

    SkinPreview* preview = memnew(SkinPreview);
    preview->set_name("SkinPreview");
    preview->set_anchors_preset(Control::PRESET_CENTER);
    preview->set_offset(SIDE_LEFT, -200.0);
    preview->set_offset(SIDE_RIGHT, 200.0);
    preview->set_offset(SIDE_TOP, -220.0);
    preview->set_offset(SIDE_BOTTOM, 220.0);
    page->add_child(preview);
    skin_preview_ = preview;

    skin_hint_ = maker_exit_hint(s);
    page->add_child(skin_hint_);

    skin_toggle_ = maker_button("DarkModeToggle", mode_label(skin_dark_mode_), s);
    skin_toggle_->set_toggle_mode(true);
    skin_toggle_->set_pressed(skin_dark_mode_);
    place_top_right(skin_toggle_, s, 0);
    skin_toggle_->connect("pressed", callable_mp(this, &SettingsMenu::on_skin_dark_mode));
    page->add_child(skin_toggle_);

    skin_uv_toggle_ = maker_button("UvOverlayToggle", "UV OVERLAY", s);
    skin_uv_toggle_->set_toggle_mode(true);
    place_top_right(skin_uv_toggle_, s, 1);
    skin_uv_toggle_->connect("pressed", callable_mp(this, &SettingsMenu::on_skin_uv_overlay));
    page->add_child(skin_uv_toggle_);

    skin_undo_btn_ = maker_button("PaintUndo", "UNDO", s);
    skin_undo_btn_->set_disabled(true);
    place_top_right(skin_undo_btn_, s, 3);
    skin_undo_btn_->connect("pressed", callable_mp(this, &SettingsMenu::on_skin_undo));
    // The node owns the stroke stack; the button follows its signal rather than
    // guessing when a stroke became undoable.
    preview->connect("paint_history_changed",
                     callable_mp(this, &SettingsMenu::on_skin_undo_state));
    page->add_child(skin_undo_btn_);

    skin_tool_btn_ = maker_button("SkinTool", "DRAW", s);
    place_top_right(skin_tool_btn_, s, 2);
    skin_tool_btn_->connect("pressed", callable_mp(this, &SettingsMenu::on_skin_tool));
    page->add_child(skin_tool_btn_);

    skin_name_edit_ = memnew(LineEdit);
    skin_name_edit_->set_name("SkinName");
    skin_name_edit_->set_text("myskin");
    skin_name_edit_->set_placeholder("skin name");
    skin_name_edit_->set_max_length(32);
    skin_name_edit_->add_theme_font_override("font", settings_menu_detail::munro_font());
    skin_name_edit_->add_theme_font_size_override("font_size", int(kUnitFont * s));
    place_bottom_right(skin_name_edit_, s, 2);
    page->add_child(skin_name_edit_);

    skin_save_btn_ = maker_button("SkinSave", "SAVE", s);
    place_bottom_right(skin_save_btn_, s, 1);
    skin_save_btn_->connect("pressed", callable_mp(this, &SettingsMenu::on_skin_save));
    page->add_child(skin_save_btn_);

    skin_load_btn_ = maker_button("SkinLoad", "LOAD", s);
    place_bottom_right(skin_load_btn_, s, 0);
    skin_load_btn_->connect("pressed", callable_mp(this, &SettingsMenu::open_skin_gallery));
    page->add_child(skin_load_btn_);

    HBoxContainer* noise_row = maker_noise_row(s);
    skin_noise_label_ = maker_noise_label(s);
    Control* noise_control = make_slider(skin_noise_, 0.0, 100.0, 1.0,
                                         callable_mp(this, &SettingsMenu::on_skin_noise));
    noise_control->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    noise_control->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
    noise_row->add_child(skin_noise_label_);
    noise_row->add_child(noise_control);
    page->add_child(noise_row);
    skin_noise_slider_ =
        Object::cast_to<HSlider>(noise_control->get_meta("slider").operator Object*());
    skin_noise_value_ =
        Object::cast_to<Label>(noise_control->get_meta("value_label").operator Object*());

    page->add_child(build_skin_gallery(s));

    apply_skin_palette();
    return page;
}

Control* SettingsMenu::build_block_maker_page() {
    const double s = ui_scale();
    Control* page = make_page();

    block_bg_ = memnew(ColorRect);
    block_bg_->set_anchors_preset(Control::PRESET_FULL_RECT);
    block_bg_->set_mouse_filter(Control::MOUSE_FILTER_STOP);
    page->add_child(block_bg_);

    block_title_ = make_title("BLOCK MAKER");
    block_title_->set_anchors_preset(Control::PRESET_TOP_WIDE);
    block_title_->set_offset(SIDE_TOP, 20.0 * s);
    block_title_->set_offset(SIDE_BOTTOM, 60.0 * s);
    page->add_child(block_title_);

    block_picker_ = maker_picker("BlockPicker");
    block_picker_->connect("color_changed", callable_mp(this, &SettingsMenu::on_block_color));
    page->add_child(block_picker_);

    block_hex_ = maker_hex(s);
    page->add_child(block_hex_);

    BlockPreview* preview = memnew(BlockPreview);
    preview->set_name("BlockPreview");
    preview->set_anchors_preset(Control::PRESET_CENTER);
    preview->set_offset(SIDE_LEFT, -200.0);
    preview->set_offset(SIDE_RIGHT, 200.0);
    preview->set_offset(SIDE_TOP, -180.0);
    preview->set_offset(SIDE_BOTTOM, 180.0);
    page->add_child(preview);
    block_preview_ = preview;

    block_dark_toggle_ = maker_button("BlockDarkModeToggle", mode_label(skin_dark_mode_), s);
    block_dark_toggle_->set_toggle_mode(true);
    block_dark_toggle_->set_pressed(skin_dark_mode_);
    place_top_right(block_dark_toggle_, s, 0);
    block_dark_toggle_->connect("pressed", callable_mp(this, &SettingsMenu::on_block_dark_mode));
    page->add_child(block_dark_toggle_);

    block_uv_toggle_ = maker_button("BlockUvOverlayToggle", "UV OVERLAY", s);
    block_uv_toggle_->set_toggle_mode(true);
    place_top_right(block_uv_toggle_, s, 1);
    block_uv_toggle_->connect("pressed", callable_mp(this, &SettingsMenu::on_block_uv_overlay));
    page->add_child(block_uv_toggle_);

    block_hint_ = maker_exit_hint(s);
    page->add_child(block_hint_);

    block_undo_btn_ = maker_button("BlockUndo", "UNDO", s);
    block_undo_btn_->set_disabled(true);
    place_top_right(block_undo_btn_, s, 3);
    block_undo_btn_->connect("pressed", callable_mp(this, &SettingsMenu::on_block_undo));
    preview->connect("paint_history_changed",
                     callable_mp(this, &SettingsMenu::on_block_undo_state));
    page->add_child(block_undo_btn_);

    block_tool_btn_ = maker_button("BlockTool", "DRAW", s);
    place_top_right(block_tool_btn_, s, 2);
    block_tool_btn_->connect("pressed", callable_mp(this, &SettingsMenu::on_block_tool));
    page->add_child(block_tool_btn_);

    block_name_edit_ = memnew(LineEdit);
    block_name_edit_->set_name("BlockName");
    block_name_edit_->set_text("myblock");
    block_name_edit_->set_placeholder("block name");
    block_name_edit_->set_max_length(32);
    block_name_edit_->add_theme_font_override("font", settings_menu_detail::munro_font());
    block_name_edit_->add_theme_font_size_override("font_size", int(kUnitFont * s));
    place_bottom_right(block_name_edit_, s, 2);
    page->add_child(block_name_edit_);

    block_load_btn_ = maker_button("BlockLoad", "LOAD", s);
    place_bottom_right(block_load_btn_, s, 0);
    block_load_btn_->connect("pressed", callable_mp(this, &SettingsMenu::open_block_gallery));
    page->add_child(block_load_btn_);

    block_save_btn_ = maker_button("BlockSave", "SAVE", s);
    place_bottom_right(block_save_btn_, s, 1);
    block_save_btn_->connect("pressed", callable_mp(this, &SettingsMenu::on_block_save));
    page->add_child(block_save_btn_);

    HBoxContainer* noise_row = maker_noise_row(s);
    block_noise_label_ = maker_noise_label(s);
    Control* noise_control = make_slider(block_noise_, 0.0, 100.0, 1.0,
                                         callable_mp(this, &SettingsMenu::on_block_noise));
    noise_control->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    noise_control->set_v_size_flags(Control::SIZE_SHRINK_CENTER);
    noise_row->add_child(block_noise_label_);
    noise_row->add_child(noise_control);
    page->add_child(noise_row);
    block_noise_slider_ =
        Object::cast_to<HSlider>(noise_control->get_meta("slider").operator Object*());
    block_noise_value_ =
        Object::cast_to<Label>(noise_control->get_meta("value_label").operator Object*());

    page->add_child(build_block_gallery(s));

    // The block page carries the skin page's palette, so its controls are styled
    // once here and again by apply_block_palette() when the mode changes.
    const bool dark = skin_dark_mode_;
    const Color fg = dark ? Color(1, 1, 1, 1) : Color(0, 0, 0, 1);
    Button* buttons[] = {block_undo_btn_, block_tool_btn_, block_save_btn_, block_load_btn_,
                         block_dark_toggle_, block_uv_toggle_};
    for (Button* button : buttons) {
        if (button != nullptr) {
            style_skin_button(button, fg, dark);
        }
    }

    apply_block_palette();
    return page;
}

