// The settings menu's row and card builders: the heading rows with their section
// code icons, the area cards of the merged settings page, the two row shapes
// (a column cell and a full-width span), the button factory every page uses, and
// the "Label: value" metadata the row handlers read. The pages hand these an
// Array row and get a Control back, which is what lets one scrolling frame draw
// every page.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/settings_menu_internal.hpp"
#include "godot_bindings/ui_art.hpp"

#include <godot_cpp/classes/box_container.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/color_picker_button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/style_box_flat.hpp>
#include <godot_cpp/classes/style_box_texture.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/core/binder_common.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

using namespace godot;
namespace detail = settings_menu_detail;

namespace {

int32_t px(double units, double ui_scale) {
    return static_cast<int32_t>(std::lround(units * ui_scale));
}

// The value a row's control was last given, or nil when it has never been given
// one. Godot 4's get_meta() prints "does not have any 'meta' values with the key
// 'row_value'" even when a default is supplied, and a row is built and relabelled
// again on every page open, so the plain form printed that once per open. Asking
// has_meta() first is the quiet way to read an optional key.
Variant stored_row_value(Control* control) {
    return control->has_meta("row_value") ? control->get_meta("row_value") : Variant();
}

// A live object, not a dangling pointer: the script guards its labels with
// `is_instance_valid`, and a maker page's hint can outlive its page.
bool alive(Object* object) {
    return object != nullptr && UtilityFunctions::is_instance_id_valid(object->get_instance_id());
}

}  // namespace

Ref<StyleBoxFlat> SettingsMenu::flat_style(const Color& color, double radius) {
    Ref<StyleBoxFlat> style;
    style.instantiate();
    style->set_bg_color(color);
    if (radius > 0.0) {
        style->set_corner_radius_all(static_cast<int32_t>(std::lround(radius)));
    }
    return style;
}

// A card's own surface: the content box's colour, one unit of the box's outline
// around it, and the same 4 units of padding every row already assumes.
Ref<StyleBoxFlat> SettingsMenu::card_style(double u) {
    Ref<StyleBoxFlat> style;
    style.instantiate();
    style->set_bg_color(detail::card_color());
    style->set_border_color(detail::box_border_color());
    style->set_border_width_all(std::max(1, px(kUnitCardBorder, u)));
    style->set_content_margin_all(px(kUnitBoxPad, u));
    return style;
}

HBoxContainer* SettingsMenu::make_heading_row(const Array& section, bool is_category,
                                              const Dictionary& codec, double grid_w, double u,
                                              bool across) {
    HBoxContainer* heading_row = memnew(HBoxContainer);
    heading_row->set_custom_minimum_size(Vector2(grid_w * u, kUnitHeadingH * u));
    heading_row->set_h_size_flags(across ? Control::SIZE_FILL : Control::SIZE_SHRINK_CENTER);
    heading_row->add_theme_constant_override("separation", px(kUnitRowGap, u));
    heading_row->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    // Marked so the filter can take a heading away with the rows under it: a
    // heading is not a row and carries no name of its own.
    heading_row->set_meta("heading", true);

    Label* heading = memnew(Label);
    heading->set_text(String(section[0]));
    heading->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_LEFT);
    heading->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
    heading->add_theme_font_override("font", detail::munro_font());
    heading->add_theme_font_size_override("font_size", px(kUnitFont, u));
    heading->add_theme_color_override("font_color", is_category ? detail::category_color()
                                                                : detail::heading_color());
    heading->set_h_size_flags(across ? Control::SIZE_EXPAND_FILL : Control::SIZE_SHRINK_BEGIN);
    heading->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    heading->set_meta("is_heading", true);
    heading_row->add_child(heading);

    if (!is_category) {
        return heading_row;
    }
    // The Sky category has no code of its own: its rows travel in the Advanced
    // Rendering FAR code, so only its reset icon is shown.
    if (codec.has("export") && codec.has("import")) {
        Button* export_button = make_icon_button(detail::export_texture(), kUnitHeadingIconW);
        export_button->set_tooltip_text("Export this section");
        export_button->connect("pressed", callable_mp(this, &SettingsMenu::on_export_section).bind(codec));
        heading_row->add_child(export_button);

        Button* import_button = make_icon_button(detail::import_texture(), kUnitHeadingIconW);
        import_button->set_tooltip_text("Import this section");
        import_button->connect("pressed", callable_mp(this, &SettingsMenu::on_import_section).bind(codec));
        heading_row->add_child(import_button);
    }
    Button* reset_all = make_icon_button(detail::undo_texture(), kUnitHeadingIconW);
    reset_all->set_tooltip_text("Reset this section");
    Array section_resets;
    const Array rows = section[1];
    for (int64_t i = 0; i < rows.size(); i++) {
        const Array row = rows[i];
        if (row.size() > 2 && row[2].get_type() != Variant::NIL) {
            section_resets.append(row[2]);
        }
    }
    if (!section_resets.is_empty()) {
        reset_all->connect("pressed",
                           callable_mp(this, &SettingsMenu::on_reset_section_rows).bind(section_resets));
    }
    heading_row->add_child(reset_all);
    return heading_row;
}

// One area on the card page: a bordered panel holding its heading row, the line
// saying what it holds, and its rows in one column. It returns the VBox the rows
// go into and adds the card to the page itself, so the page's section loop fills a
// card and a flat column the same way.
VBoxContainer* SettingsMenu::make_area_card(VBoxContainer* body, const Array& section, bool is_category,
                                            const Dictionary& codec, double grid_w, double u) {
    PanelContainer* card = memnew(PanelContainer);
    card->add_theme_stylebox_override("panel", card_style(u));
    card->set_h_size_flags(Control::SIZE_FILL);
    card->set_meta("area_card", true);

    VBoxContainer* inner = memnew(VBoxContainer);
    inner->add_theme_constant_override("separation", px(kUnitGap, u));
    card->add_child(inner);
    inner->add_child(make_heading_row(section, is_category, codec, grid_w, u, true));
    const String blurb = section.size() > 4 ? String(section[4]) : String();
    inner->add_child(make_card_blurb(blurb, grid_w, u));
    body->add_child(card);
    return inner;
}

// The line under a card's name: what the area is for, in one line. A card with
// nothing to say draws none of it rather than an empty row.
Label* SettingsMenu::make_card_blurb(const String& text, double grid_w, double u) {
    Label* blurb = memnew(Label);
    blurb->set_text(text);
    blurb->set_visible(text != String());
    blurb->set_clip_text(true);
    blurb->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_LEFT);
    blurb->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
    blurb->set_custom_minimum_size(Vector2(grid_w * u, 0.0));
    blurb->add_theme_font_override("font", detail::munro_font());
    blurb->add_theme_font_size_override("font_size", px(kUnitFont, u));
    blurb->add_theme_color_override("font_color", detail::card_desc_color());
    blurb->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    blurb->set_meta("card_blurb", true);
    return blurb;
}

// A card's row: the name on the left, its control on the right, its reset beside
// that. The name is its own label rather than text inside the control, which is
// what took a slider's value out from under its thumb.
HBoxContainer* SettingsMenu::make_card_row(const Array& row, double option_w, double reset_w,
                                           double row_gap, double u) {
    HBoxContainer* cell = memnew(HBoxContainer);
    cell->set_custom_minimum_size(
        Vector2((kUnitCardLabelW + kUnitColGap + option_w + row_gap + reset_w) * u, kUnitButtonH * u));
    cell->add_theme_constant_override("separation", px(kUnitColGap, u));
    cell->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);

    Label* name_label = memnew(Label);
    name_label->set_text(String(row[0]));
    name_label->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    name_label->set_clip_text(true);
    name_label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_LEFT);
    name_label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
    name_label->add_theme_font_override("font", detail::munro_font());
    name_label->add_theme_font_size_override("font_size", px(kUnitFont, u));
    name_label->add_theme_color_override("font_color", Color(1, 1, 1));
    name_label->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    name_label->set_meta("card_row_label", true);
    cell->add_child(name_label);

    Control* control = Object::cast_to<Control>(row[1].operator Object*());
    if (control != nullptr) {
        control->set_custom_minimum_size(Vector2(option_w * u, kUnitButtonH * u));
        split_row_control(control, String(row[0]));
        HBoxContainer* right = memnew(HBoxContainer);
        right->set_h_size_flags(Control::SIZE_SHRINK_END);
        right->add_theme_constant_override("separation", px(row_gap, u));
        right->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
        right->add_child(control);
        const Variant reset = row.size() > 2 ? row[2] : Variant();
        if (reset.get_type() != Variant::NIL) {
            Button* undo = make_undo_button();
            undo->set_custom_minimum_size(Vector2(reset_w * u, kUnitButtonH * u));
            undo->connect("pressed", reset);
            right->add_child(undo);
        }
        cell->add_child(right);
    }
    return cell;
}

// Give a row's control its value ALONE, and put a slider's value in a column of
// its own: the row's name is the label beside it, so the control holds nothing but
// what it is set to and no text can be drawn under a thumb.
void SettingsMenu::split_row_control(Control* control, const String& label_text) {
    apply_row_label(control, label_text);
    control->set_meta("row_label", "");
    row_value(control, stored_row_value(control));
    if (control->has_meta("slider")) {
        split_slider_box(control);
    }
    // A colour swatch keeps its colour and loses the caption that used to name it:
    // the row's label does that now.
    if (control->has_meta("caption_label")) {
        Label* caption =
            Object::cast_to<Label>(control->get_meta("caption_label", Variant()).operator Object*());
        if (alive(caption)) {
            caption->set_text(String());
        }
    }
}

// A slider box as the card page draws it: the track and the value side by side, a
// unit apart. The box keeps the metas every row handler reads (`slider`,
// `value_label`), so a setter that writes the slider still reaches it.
void SettingsMenu::split_slider_box(Control* box) {
    if (!box->has_meta("slider") || !box->has_meta("value_label")) {
        return;
    }
    HSlider* slider = Object::cast_to<HSlider>(box->get_meta("slider", Variant()).operator Object*());
    Label* value = Object::cast_to<Label>(box->get_meta("value_label", Variant()).operator Object*());
    if (!alive(slider) || !alive(value)) {
        return;
    }
    const double u = ui_scale();
    // get_children() is a copy, so the box can lose its children as it is walked.
    const Array children = box->get_children();
    for (int64_t i = 0; i < children.size(); i++) {
        Node* child = Object::cast_to<Node>(children[i].operator Object*());
        if (child != nullptr) {
            box->remove_child(child);
        }
    }
    HBoxContainer* row = memnew(HBoxContainer);
    // The box is a plain Control, so the column inside it has to be given the box's
    // rect: a container child of a non-container would keep its own minimum width.
    row->set_anchors_preset(Control::PRESET_FULL_RECT);
    row->add_theme_constant_override("separation", px(kUnitRowGap, u));
    row->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    slider->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    value->set_custom_minimum_size(Vector2(kUnitCardValueW * u, 0.0));
    value->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_RIGHT);
    row->add_child(slider);
    row->add_child(value);
    box->add_child(row);
}

// A page's own title, the label the scrolling frame puts across the top.
Label* SettingsMenu::page_title(Control* page) {
    if (page == nullptr) {
        return nullptr;
    }
    const Array children = page->get_children();
    for (int64_t i = 0; i < children.size(); i++) {
        Label* label = Object::cast_to<Label>(children[i].operator Object*());
        if (label != nullptr && label->has_meta("page_title")) {
            return label;
        }
    }
    return nullptr;
}

// That row's own width, with the option on the left and its reset on the right.
Control* SettingsMenu::make_row_cell(const Array& row, double cell_w, double reset_w, double row_gap,
                                     double option_w, double u) {
    HBoxContainer* cell = memnew(HBoxContainer);
    cell->set_custom_minimum_size(Vector2(cell_w * u, kUnitButtonH * u));
    cell->add_theme_constant_override("separation", px(row_gap, u));
    cell->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);

    Control* control = Object::cast_to<Control>(row[1].operator Object*());
    if (control == nullptr) {
        return cell;
    }
    control->set_custom_minimum_size(Vector2(option_w * u, kUnitButtonH * u));
    // A "pair" row puts two widgets in one option column: the label belongs to the
    // first of them, so the row still reads "CRT Screen: On" instead of the box
    // being handed a label it has no text to show.
    if (row.size() > 3 && String(row[3]) == "pair") {
        const Array children = control->get_children();
        for (int64_t i = 0; i < children.size(); i++) {
            Control* child = Object::cast_to<Control>(children[i].operator Object*());
            if (child != nullptr) {
                apply_row_label(child, String(row[0]));
                break;
            }
        }
    } else {
        apply_row_label(control, String(row[0]));
    }
    cell->add_child(control);

    const Variant reset = row.size() > 2 ? row[2] : Variant();
    if (reset.get_type() != Variant::NIL) {
        Button* undo = make_undo_button();
        undo->set_custom_minimum_size(Vector2(reset_w * u, kUnitButtonH * u));
        undo->connect("pressed", reset);
        cell->add_child(undo);
    }
    return cell;
}

// Something that is not an option -- a live preview -- spanning the whole box.
Control* SettingsMenu::make_span_row(const Array& row, double grid_w, double u) {
    HBoxContainer* holder = memnew(HBoxContainer);
    holder->set_custom_minimum_size(Vector2(grid_w * u, 0.0));
    holder->set_h_size_flags(Control::SIZE_SHRINK_CENTER);
    holder->set_alignment(BoxContainer::ALIGNMENT_CENTER);
    holder->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);

    Control* control = Object::cast_to<Control>(row[1].operator Object*());
    if (control == nullptr) {
        return holder;
    }
    if (control->get_custom_minimum_size() == Vector2()) {
        control->set_custom_minimum_size(Vector2(kUnitButtonW * u, kUnitButtonH * u));
    }
    holder->add_child(control);
    // A hint span row is only a status line: while its hint has no message the row
    // must take no space at all.
    if (control->has_meta("hint_label")) {
        control->set_custom_minimum_size(Vector2(grid_w * u, kUnitButtonH * u));
        holder->set_visible(control->is_visible());
        control->connect("visibility_changed",
                         callable_mp(this, &SettingsMenu::on_span_visibility_changed)
                             .bind(as_variant(holder), as_variant(control)));
    }
    return holder;
}

// Give a row its label: the widget's own text becomes "Label: value", except for
// a colour swatch, which has no value to show and is labelled by its purpose.
void SettingsMenu::apply_row_label(Control* control, const String& label) {
    row_label(control, label);
    if (ColorPickerButton* picker = Object::cast_to<ColorPickerButton>(control)) {
        picker->set_text(label);
        Label* caption =
            Object::cast_to<Label>(picker->get_meta("caption_label", Variant()).operator Object*());
        if (alive(caption)) {
            caption->set_text(label);
        }
        return;
    }
    // A slider's box is a plain Control: its value lives in a Label drawn over the
    // track, and it has no text of its own to fall back on.
    if (control->has_meta("value_label")) {
        row_value(control, stored_row_value(control));
        return;
    }
    Variant existing = stored_row_value(control);
    if (existing.get_type() == Variant::NIL) {
        existing = control->get("text");
    }
    row_value(control, existing.get_type() == Variant::NIL ? String() : String(existing));
}

