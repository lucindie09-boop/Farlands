#include "godot_bindings/liquid_texture_lab.hpp"

#include "godot_bindings/liquid_texture_lab_internal.hpp"

#include <godot_cpp/classes/box_container.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/color_picker_button.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/grid_container.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/margin_container.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/scroll_container.hpp>
#include <godot_cpp/classes/style_box.hpp>
#include <godot_cpp/classes/texture_rect.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

using namespace godot;
namespace lab = VoxelEngine::liquid_lab;

namespace {
Ref<StyleBox> style_of(const Variant& value) {
    return Ref<StyleBox>(Object::cast_to<StyleBox>(value.operator Object*()));
}
}  // namespace

Label* LiquidTextureLab::make_label(const String& text, double size, const Color& color) {
    Label* label = memnew(Label);
    label->set_text(text);
    if (font_.is_valid()) {
        label->add_theme_font_override("font", font_);
    }
    label->add_theme_font_size_override("font_size",
                                        static_cast<int32_t>(std::round(size * scale_)));
    label->add_theme_color_override("font_color", color);
    return label;
}

void LiquidTextureLab::add_section(Node* parent, const String& text) {
    parent->add_child(make_label(text, 13.0, Color(0.6, 0.85, 1.0)));
}

Button* LiquidTextureLab::footer_button(Node* parent, const String& text,
                                        const Callable& action) {
    Button* button = memnew(Button);
    button->set_text(text);
    if (font_.is_valid()) {
        button->add_theme_font_override("font", font_);
    }
    button->add_theme_font_size_override("font_size", 13);
    button->connect("pressed", action);
    parent->add_child(button);
    return button;
}

void LiquidTextureLab::build_ui() {
    // The lab is a dense tool, so it keeps its own 1:1 unit grid rather than the makers'
    // GUI scale: at the makers' 40-px rows its thirty settings did not fit on the screen
    // at any window size and the list had to be scrolled.
    scale_ = 1.0;
    layer_ = memnew(CanvasLayer);
    layer_->set_layer(100);  // above the HUD
    layer_->set_visible(false);
    add_child(layer_);

    Control* root = memnew(Control);
    root->set_anchors_preset(Control::PRESET_FULL_RECT);
    root->set_mouse_filter(Control::MOUSE_FILTER_STOP);
    layer_->add_child(root);

    ColorRect* backdrop = memnew(ColorRect);
    backdrop->set_color(Color(0.0, 0.0, 0.0, 0.55));
    backdrop->set_anchors_preset(Control::PRESET_FULL_RECT);
    backdrop->set_mouse_filter(Control::MOUSE_FILTER_STOP);
    root->add_child(backdrop);

    MarginContainer* margin = memnew(MarginContainer);
    margin->set_anchors_preset(Control::PRESET_FULL_RECT);
    margin->add_theme_constant_override("margin_left", 16);
    margin->add_theme_constant_override("margin_right", 16);
    margin->add_theme_constant_override("margin_top", 16);
    margin->add_theme_constant_override("margin_bottom", 16);
    root->add_child(margin);

    // The lab is a panel of the interface, not a sheet of controls laid on the world: the
    // same framed box the menus use, filling the window, so the rows and the previews have
    // the room they were being squeezed out of.
    PanelContainer* shell = memnew(PanelContainer);
    if (ui_art_.is_valid()) {
        shell->add_theme_stylebox_override(
            "panel", style_of(ui_art_->call("panel", 1.0, Color(1, 1, 1, 1), 10.0)));
    }
    margin->add_child(shell);

    VBoxContainer* column = memnew(VBoxContainer);
    column->add_theme_constant_override("separation", 8);
    shell->add_child(column);

    Label* title = make_label("LIQUID TEXTURE LAB   \u2014   ESC to close", 18.0,
                              Color(0.75, 0.95, 1.0));
    column->add_child(title);

    HBoxContainer* body = memnew(HBoxContainer);
    body->add_theme_constant_override("separation", 12);
    body->set_v_size_flags(Control::SIZE_EXPAND_FILL);
    column->add_child(body);

    build_settings_column(body);
    build_preview_column(body);

    VBoxContainer* footers = memnew(VBoxContainer);
    footers->add_theme_constant_override("separation", 3);
    column->add_child(footers);
    build_footer(footers);

    style_house_controls(root);
}

// The lab is a tool of the same interface as the menus, so its controls wear the same
// art. They are found by walking the tree once after it is built rather than at each of
// the two dozen places a control is made, so a control added later is styled too.
void LiquidTextureLab::style_house_controls(Node* node) {
    if (ui_art_.is_null()) {
        return;
    }
    const Array children = node->get_children();
    for (int64_t i = 0; i < children.size(); ++i) {
        Node* const child = Object::cast_to<Node>(children[i]);
        if (child == nullptr) {
            continue;
        }
        if (HSlider* const slider = Object::cast_to<HSlider>(child); slider != nullptr) {
            ui_art_->call("style_slider", slider, 1.0);
        } else if (LineEdit* const edit = Object::cast_to<LineEdit>(child); edit != nullptr) {
            ui_art_->call("style_line_edit", edit, 1.0, Color(1, 1, 1, 1), true);
        } else if (Button* const button = Object::cast_to<Button>(child); button != nullptr) {
            ui_art_->call("style_button", button, 1.0, Color(1, 1, 1, 1), 3.0);
            // The bevel art carries no content margin, so a button sized by its label
            // alone sat 28 px tall beside a 40-px slider. Every control in a row is one
            // row tall.
            const Vector2 minimum = button->get_custom_minimum_size();
            button->set_custom_minimum_size(
                Vector2(minimum.x, std::max(minimum.y, static_cast<real_t>(22.0))));
        }
        style_house_controls(child);
    }
}

HBoxContainer* LiquidTextureLab::row_shell(Node* parent, const char* label) {
    HBoxContainer* row = memnew(HBoxContainer);
    row->add_theme_constant_override("separation", 6);
    parent->add_child(row);
    Label* name_label = make_label(label, 13.0, Color(0.85, 0.87, 0.9));
    // Flush left, in line with the section headers above it, and one fixed width so every
    // slider starts at the same x. The number is drawn on the track, not in a column.
    name_label->set_custom_minimum_size(Vector2(lab::kRowLabelW, 0.0));
    name_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_LEFT);
    row->add_child(name_label);
    return row;
}

// The slider with its value drawn on the track, the way the makers' NOISE row does it: a
// number in a column of its own was most of the gap a row carried.
Control* LiquidTextureLab::slider_stack(HBoxContainer* row, const char* key) {
    Control* box = memnew(Control);
    box->set_custom_minimum_size(Vector2(0.0, 20.0));
    box->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    HSlider* slider = memnew(HSlider);
    slider->set_anchors_preset(Control::PRESET_FULL_RECT);
    box->add_child(slider);
    Label* value_label = make_label("", 12.0, Color(0.98, 0.98, 0.8));
    value_label->set_anchors_preset(Control::PRESET_FULL_RECT);
    value_label->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    value_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
    value_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
    box->add_child(value_label);
    value_labels_[key] = value_label;
    sliders_[key] = slider;
    row->add_child(box);
    return box;
}

void LiquidTextureLab::add_slider_row(Node* parent, const char* key, const char* label,
                                      double low, double high, double step) {
    HBoxContainer* row = row_shell(parent, label);
    slider_stack(row, key);
    HSlider* const slider = sliders_[key];
    slider->connect("value_changed",
                    callable_mp(this, &LiquidTextureLab::on_slider_changed).bind(String(key)));
    slider->set_min(low);
    slider->set_max(high);
    slider->set_step(step);
}

void LiquidTextureLab::add_int_row(Node* parent, const char* key, const char* label, double low,
                                   double high, double step) {
    add_slider_row(parent, key, label, low, high, step);
}

void LiquidTextureLab::add_float_row(Node* parent, const char* key, const char* label, double low,
                                     double high, double step) {
    add_slider_row(parent, key, label, low, high, step);
}

void LiquidTextureLab::add_check_row(Node* parent, const char* key, const char* label) {
    // A toggle button, not a CheckButton: the house art gives it the same row as every
    // other setting, and a switch reads as ON when its bevel is held down.
    Button* box = memnew(Button);
    box->set_text(label);
    box->set_toggle_mode(true);
    box->set_text_alignment(HORIZONTAL_ALIGNMENT_LEFT);
    // As wide as its own name: a switch stretched to the column's width reads as a bar.
    box->set_h_size_flags(Control::SIZE_SHRINK_BEGIN);
    if (font_.is_valid()) {
        box->add_theme_font_override("font", font_);
    }
    box->add_theme_font_size_override("font_size", 13);
    box->connect("toggled", callable_mp(this, &LiquidTextureLab::on_check_toggled).bind(String(key)));
    parent->add_child(box);
    checks_[key] = box;
}

void LiquidTextureLab::build_settings_column(Control* body) {
    ScrollContainer* scroll = memnew(ScrollContainer);
    // Two columns of compact rows. One column at the house scale was taller than the
    // window; one column at this scale was a strip of hairlines 530 px long.
    scroll->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    scroll->set_v_size_flags(Control::SIZE_EXPAND_FILL);
    scroll->set_stretch_ratio(1.0F);
    scroll->set_horizontal_scroll_mode(ScrollContainer::SCROLL_MODE_DISABLED);
    body->add_child(scroll);

    HBoxContainer* columns = memnew(HBoxContainer);
    columns->add_theme_constant_override("separation", 14);
    columns->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    scroll->add_child(columns);
    VBoxContainer* left = memnew(VBoxContainer);
    VBoxContainer* right = memnew(VBoxContainer);
    for (VBoxContainer* const column : {left, right}) {
        column->add_theme_constant_override("separation", 4);
        column->set_h_size_flags(Control::SIZE_EXPAND_FILL);
        columns->add_child(column);
    }

    // Style + seed + shape + loop -------------------------------------------
    add_section(left, "STYLE");
    // One button that cycles, not three: three chips the width of a word for one choice.
    preset_button_ = memnew(Button);
    preset_button_->set_text(settings_.has("style")
                                 ? static_cast<String>(settings_.get("style", "water")).capitalize()
                                 : String("Water"));
    preset_button_->set_tooltip_text("Click to change style: water, lava, acid");
    if (font_.is_valid()) {
        preset_button_->add_theme_font_override("font", font_);
    }
    preset_button_->add_theme_font_size_override("font_size", 13);
    preset_button_->set_h_size_flags(Control::SIZE_SHRINK_BEGIN);
    preset_button_->set_custom_minimum_size(Vector2(90.0, 0.0));
    preset_button_->connect("pressed", callable_mp(this, &LiquidTextureLab::cycle_style));
    left->add_child(preset_button_);

    HBoxContainer* seed_row = memnew(HBoxContainer);
    seed_row->add_theme_constant_override("separation", 6);
    left->add_child(seed_row);
    Label* seed_label = make_label("Seed", 12.0, Color(0.85, 0.87, 0.9));
    seed_label->set_custom_minimum_size(Vector2(lab::kRowLabelW, 0.0));
    seed_row->add_child(seed_label);
    seed_edit_ = memnew(LineEdit);
    seed_edit_->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    if (font_.is_valid()) {
        seed_edit_->add_theme_font_override("font", font_);
    }
    seed_edit_->add_theme_font_size_override("font_size", 13);
    seed_edit_->connect("text_submitted", callable_mp(this, &LiquidTextureLab::on_seed_submitted));
    seed_edit_->connect("focus_exited", callable_mp(this, &LiquidTextureLab::commit_seed));
    seed_row->add_child(seed_edit_);
    Button* roll = memnew(Button);
    roll->set_text("Roll");
    if (font_.is_valid()) {
        roll->add_theme_font_override("font", font_);
    }
    roll->add_theme_font_size_override("font_size", 13);
    roll->set_custom_minimum_size(Vector2(52.0, 0.0));
    roll->connect("pressed", callable_mp(this, &LiquidTextureLab::on_roll_pressed));
    seed_row->add_child(roll);

    add_section(left, "SHAPE");
    for (const lab::SliderRow& row : lab::kIntRows) {
        if (String(row.key) == "loop_window") {
            continue;  // its own section, below
        }
        add_int_row(left, row.key, row.label, row.low, row.high, row.step);
    }

    add_section(left, "LOOP");
    for (const lab::CheckRow& row : lab::kLoopChecks) {
        add_check_row(left, row.key, row.label);
    }
    for (const lab::SliderRow& row : lab::kIntRows) {
        if (String(row.key) == "loop_window") {
            add_int_row(left, row.key, row.label, row.low, row.high, row.step);
        }
    }

    // Automaton + ramp ------------------------------------------------------
    add_section(right, "AUTOMATON");
    HBoxContainer* kernel_row = memnew(HBoxContainer);
    kernel_row->add_theme_constant_override("separation", 6);
    right->add_child(kernel_row);
    Label* kernel_label = make_label("Kernel", 12.0, Color(0.85, 0.87, 0.9));
    kernel_label->set_custom_minimum_size(Vector2(lab::kRowLabelW, 0.0));
    kernel_row->add_child(kernel_label);
    kernel_pick_ = memnew(OptionButton);
    kernel_pick_->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    if (font_.is_valid()) {
        kernel_pick_->add_theme_font_override("font", font_);
    }
    kernel_pick_->add_theme_font_size_override("font_size", 13);
    for (const char* const kernel : lab::kKernels) {
        kernel_pick_->add_item(kernel);
    }
    kernel_pick_->connect("item_selected",
                          callable_mp(this, &LiquidTextureLab::on_kernel_selected));
    kernel_row->add_child(kernel_pick_);
    for (const lab::SliderRow& row : lab::kFloatRows) {
        add_float_row(right, row.key, row.label, row.low, row.high, row.step);
    }
    for (const lab::CheckRow& row : lab::kCheckRows) {
        add_check_row(right, row.key, row.label);
    }

    add_section(right, "RAMP");
    HBoxContainer* stops_row = memnew(HBoxContainer);
    stops_row->add_theme_constant_override("separation", 6);
    right->add_child(stops_row);
    Label* stops_label = make_label("Stops", 12.0, Color(0.85, 0.87, 0.9));
    stops_label->set_custom_minimum_size(Vector2(lab::kRowLabelW, 0.0));
    stops_row->add_child(stops_label);
    for (int32_t index = 0; index < 4; ++index) {
        ColorPickerButton* picker = memnew(ColorPickerButton);
        picker->set_custom_minimum_size(Vector2(34.0, 22.0));
        picker->set_edit_alpha(true);
        picker->connect("color_changed",
                        callable_mp(this, &LiquidTextureLab::on_ramp_color)
                            .bind(static_cast<int64_t>(index)));
        ramp_buttons_.push_back(picker);
        stops_row->add_child(picker);
    }
    add_int_row(right, lab::kRampRows[0].key, lab::kRampRows[0].label, lab::kRampRows[0].low,
                lab::kRampRows[0].high, lab::kRampRows[0].step);
    add_int_row(right, lab::kRampRows[1].key, lab::kRampRows[1].label, lab::kRampRows[1].low,
                lab::kRampRows[1].high, lab::kRampRows[1].step);
}
