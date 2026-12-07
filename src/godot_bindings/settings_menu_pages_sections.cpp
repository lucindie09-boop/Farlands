// The crosshair and block-outline sections of the settings page: every option is
// a row with its own undo, so one setting can go back to its default without
// disturbing the rest, and the rows that cannot show while their own switch is
// off are tagged so they can be dimmed.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/settings_menu_internal.hpp"

#include "godot_bindings/crosshair_preview.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/color_picker_button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

namespace {

Control* as_control(const Variant& value) {
    Object* object = value;
    return Object::cast_to<Control>(object);
}

}  // namespace

Array SettingsMenu::build_crosshair_sections() {
    const double u = ui_scale();
    // A live preview spanning the content column, above the options. It draws
    // from its own `size`, so a container has to be told how big it is.
    CrosshairPreview* preview = memnew(CrosshairPreview);
    preview->set_custom_minimum_size(Vector2(140.0, 120.0) * u);
    preview->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);

    // Status hint for import/export feedback, as the last row of the list.
    Label* crosshair_hint = make_hint_label(u);

    Dictionary controls;
    controls["cross_enabled"] = as_variant(make_toggle("cross_enabled", static_cast<bool>(crosshair_val("cross_enabled"))));
    controls["cross_color"] = as_variant(make_color("cross_color", static_cast<Color>(crosshair_val("cross_color"))));
    controls["cross_length"] =
        as_variant(make_spin(static_cast<double>(crosshair_val("cross_length")), 0.0, 40.0, 1.0, "cross_length"));
    controls["cross_thickness"] = as_variant(make_spin(static_cast<double>(crosshair_val("cross_thickness")), 0.0,
                                            10.0, 0.5, "cross_thickness"));
    controls["cross_opacity"] = as_variant(make_spin(static_cast<double>(crosshair_val("cross_opacity")), 0.0,
                                          1.0, 0.05, "cross_opacity"));
    controls["cross_spacing"] = as_variant(make_spin(static_cast<double>(crosshair_val("cross_spacing")), 0.0,
                                          10.0, 0.5, "cross_spacing"));
    controls["top_line_enabled"] =
        as_variant(make_toggle("top_line_enabled", static_cast<bool>(crosshair_val("top_line_enabled"))));
    controls["cross_rotation"] = as_variant(make_spin(static_cast<double>(crosshair_val("cross_rotation")), 0.0,
                                           360.0, 1.0, "cross_rotation"));
    controls["cross_contrast"] =
        as_variant(make_toggle("cross_contrast", static_cast<bool>(crosshair_val("cross_contrast"))));
    controls["dot_enabled"] = as_variant(make_toggle("dot_enabled", static_cast<bool>(crosshair_val("dot_enabled"))));
    controls["dot_color"] = as_variant(make_color("dot_color", static_cast<Color>(crosshair_val("dot_color"))));
    controls["dot_size"] =
        as_variant(make_spin(static_cast<double>(crosshair_val("dot_size")), 0.0, 40.0, 1.0, "dot_size"));
    controls["dot_opacity"] =
        as_variant(make_spin(static_cast<double>(crosshair_val("dot_opacity")), 0.0, 1.0, 0.05, "dot_opacity"));
    controls["dot_rotation"] =
        as_variant(make_spin(static_cast<double>(crosshair_val("dot_rotation")), 0.0, 45.0, 1.0, "dot_rotation"));
    controls["cross_dot_collision"] =
        as_variant(make_toggle("cross_dot_collision", static_cast<bool>(crosshair_val("cross_dot_collision"))));
    controls["dot_contrast"] =
        as_variant(make_toggle("dot_contrast", static_cast<bool>(crosshair_val("dot_contrast"))));

    // Every option is a row with its own undo, so one setting can go back to its
    // default without disturbing the rest. Rows that cannot show anywhere while
    // their own switch is off read dim: the cross's geometry with the cross off,
    // the dot's with the dot off, and the two dynamic-contrast toggles with them,
    // because contrast is applied to a shape that is not drawn.
    const char* cross_needs[] = {"cross_color", "cross_length", "cross_thickness", "cross_opacity",
                                "cross_spacing", "cross_rotation", "top_line_enabled",
                                "cross_contrast"};
    for (const char* field : cross_needs) {
        Array needs;
        needs.append(String("cross_enabled"));
        tag_needs(as_control(controls[String(field)]), needs);
    }
    const char* dot_needs[] = {"dot_color", "dot_size",   "dot_opacity",
                              "dot_rotation", "cross_dot_collision", "dot_contrast"};
    for (const char* field : dot_needs) {
        Array needs;
        needs.append(String("dot_enabled"));
        tag_needs(as_control(controls[String(field)]), needs);
    }
    wire_needs(controls, callable_mp(this, &SettingsMenu::crosshair_val));

    const char* cross_pairs[][2] = {
        {"Show Cross", "cross_enabled"},      {"Cross Colour", "cross_color"},
        {"Cross Length", "cross_length"},     {"Cross Thickness", "cross_thickness"},
        {"Cross Opacity", "cross_opacity"},   {"Cross Spacing", "cross_spacing"},
        {"Cross Rotation", "cross_rotation"}, {"Cross Top Line", "top_line_enabled"},
        {"Cross Dynamic Contrast", "cross_contrast"},
    };
    const char* dot_pairs[][2] = {
        {"Show Dot", "dot_enabled"},        {"Dot Colour", "dot_color"},
        {"Dot Size", "dot_size"},           {"Dot Opacity", "dot_opacity"},
        {"Dot Rotation", "dot_rotation"},   {"Dot Collision", "cross_dot_collision"},
        {"Dot Dynamic Contrast", "dot_contrast"},
    };
    Array cross_pairs_array;
    for (const auto& pair : cross_pairs) {
        Array item;
        item.append(String(pair[0]));
        item.append(String(pair[1]));
        cross_pairs_array.append(item);
    }
    Array dot_pairs_array;
    for (const auto& pair : dot_pairs) {
        Array item;
        item.append(String(pair[0]));
        item.append(String(pair[1]));
        dot_pairs_array.append(item);
    }
    const Array cross_rows = crosshair_rows(controls, cross_pairs_array);
    const Array dot_rows = crosshair_rows(controls, dot_pairs_array);

    Dictionary codec;
    codec["export"] = callable_mp(this, &SettingsMenu::export_crosshair_code);
    codec["import"] = callable_mp(this, &SettingsMenu::import_crosshair_code);
    codec["refresh"] = callable_mp(this, &SettingsMenu::cross_refresh_controls).bind(controls);
    codec["hint"] = as_variant(crosshair_hint);

    Array preview_rows;
    preview_rows.append(span_row(as_variant(preview)));
    Array preview_section;
    preview_section.append(String(""));
    preview_section.append(preview_rows);

    Array option_section;
    option_section.append(String(""));
    option_section.append(interleave(cross_rows, dot_rows));

    Array codec_section;
    codec_section.append(String(""));
    Array empty_rows;
    codec_section.append(empty_rows);
    codec_section.append(codec);

    Array hint_section;
    hint_section.append(String(""));
    Array hint_rows;
    hint_rows.append(span_row(as_variant(crosshair_hint)));
    hint_section.append(hint_rows);

    Array sections;
    sections.append(preview_section);
    sections.append(option_section);
    sections.append(codec_section);
    sections.append(hint_section);
    return sections;
}

// Rows for the crosshair page: [label, widget, undo]. The undo puts that one
// option back at its default, which is what the reference's per-row button does.
Array SettingsMenu::crosshair_rows(const Dictionary& controls, const Array& pairs) {
    Array rows;
    for (int64_t i = 0; i < pairs.size(); ++i) {
        const Array pair = pairs[i];
        const String field = pair[1];
        Array row;
        row.append(String(pair[0]));
        row.append(controls[field]);
        row.append(callable_mp(this, &SettingsMenu::reset_crosshair_field).bind(field, controls));
        rows.append(row);
    }
    return rows;
}

void SettingsMenu::reset_crosshair_field(const String& field, const Dictionary& controls) {
    Node* node = crosshair_node();
    if (node != nullptr) {
        node->set(field, crosshair_defaults_[field]);
    }
    cross_refresh_controls(controls);
    schedule_save();
}

Array SettingsMenu::build_block_outline_sections() {
    const double u = ui_scale();
    // Status hint for import/export feedback, as the last row of the list.
    Label* outline_hint = make_hint_label(u);

    Dictionary controls;
    controls["outline_enabled"] = as_variant(make_toggle_outline(
        "outline_enabled", static_cast<bool>(block_outline_val("outline_enabled"))));
    controls["outline_color"] = as_variant(make_color_outline(
        "outline_color", static_cast<Color>(block_outline_val("outline_color"))));
    controls["outline_thickness"] =
        as_variant(make_spin_outline(static_cast<double>(block_outline_val("outline_thickness")), 0.0, 0.99, 0.01,
                          "outline_thickness"));
    controls["outline_opacity"] = as_variant(make_spin_outline(
        static_cast<double>(block_outline_val("outline_opacity")), 0.0, 1.0, 0.05, "outline_opacity"));
    controls["outline_pulse_enabled"] = as_variant(make_toggle_outline(
        "outline_pulse_enabled", static_cast<bool>(block_outline_val("outline_pulse_enabled"))));
    controls["outline_pulse_speed"] = as_variant(make_spin_outline(
        static_cast<double>(block_outline_val("outline_pulse_speed")), 0.5, 10.0, 0.5,
        "outline_pulse_speed"));
    controls["outline_pulse_min_opacity"] = as_variant(make_spin_outline(
        static_cast<double>(block_outline_val("outline_pulse_min_opacity")), 0.0, 1.0, 0.05,
        "outline_pulse_min_opacity"));
    controls["outline_pulse_max_opacity"] = as_variant(make_spin_outline(
        static_cast<double>(block_outline_val("outline_pulse_max_opacity")), 0.0, 1.0, 0.05,
        "outline_pulse_max_opacity"));
    controls["fill_enabled"] =
        as_variant(make_toggle_outline("fill_enabled", static_cast<bool>(block_outline_val("fill_enabled"))));
    controls["fill_color"] =
        as_variant(make_color_outline("fill_color", static_cast<Color>(block_outline_val("fill_color"))));
    controls["fill_opacity"] = as_variant(make_spin_outline(
        static_cast<double>(block_outline_val("fill_opacity")), 0.0, 1.0, 0.05, "fill_opacity"));
    controls["fill_pulse_enabled"] = as_variant(make_toggle_outline(
        "fill_pulse_enabled", static_cast<bool>(block_outline_val("fill_pulse_enabled"))));
    controls["fill_pulse_speed"] = as_variant(make_spin_outline(
        static_cast<double>(block_outline_val("fill_pulse_speed")), 0.5, 10.0, 0.5,
        "fill_pulse_speed"));
    controls["fill_pulse_min_opacity"] = as_variant(make_spin_outline(
        static_cast<double>(block_outline_val("fill_pulse_min_opacity")), 0.0, 1.0, 0.05,
        "fill_pulse_min_opacity"));
    controls["fill_pulse_max_opacity"] = as_variant(make_spin_outline(
        static_cast<double>(block_outline_val("fill_pulse_max_opacity")), 0.0, 1.0, 0.05,
        "fill_pulse_max_opacity"));

    // The outline's own look with the outline off, the pulse rows with the pulse
    // off, and the same for the overlay: each of these would change a value that
    // nothing draws.
    const char* outline_needs[] = {"outline_color", "outline_thickness", "outline_opacity",
                                  "outline_pulse_enabled"};
    for (const char* field : outline_needs) {
        Array needs;
        needs.append(String("outline_enabled"));
        tag_needs(as_control(controls[String(field)]), needs);
    }
    const char* outline_pulse_needs[] = {"outline_pulse_speed", "outline_pulse_min_opacity",
                                        "outline_pulse_max_opacity"};
    for (const char* field : outline_pulse_needs) {
        Array needs;
        needs.append(String("outline_enabled"));
        needs.append(String("outline_pulse_enabled"));
        tag_needs(as_control(controls[String(field)]), needs);
    }
    const char* fill_needs[] = {"fill_color", "fill_opacity", "fill_pulse_enabled"};
    for (const char* field : fill_needs) {
        Array needs;
        needs.append(String("fill_enabled"));
        tag_needs(as_control(controls[String(field)]), needs);
    }
    const char* fill_pulse_needs[] = {"fill_pulse_speed", "fill_pulse_min_opacity",
                                     "fill_pulse_max_opacity"};
    for (const char* field : fill_pulse_needs) {
        Array needs;
        needs.append(String("fill_enabled"));
        needs.append(String("fill_pulse_enabled"));
        tag_needs(as_control(controls[String(field)]), needs);
    }
    wire_needs(controls, callable_mp(this, &SettingsMenu::block_outline_val));

    const char* outline_pairs[][2] = {
        {"Show Outline", "outline_enabled"},
        {"Outline Colour", "outline_color"},
        {"Outline Thickness", "outline_thickness"},
        {"Outline Opacity", "outline_opacity"},
        {"Outline Pulse", "outline_pulse_enabled"},
        {"Outline Pulse Speed", "outline_pulse_speed"},
        {"Outline Pulse Min", "outline_pulse_min_opacity"},
        {"Outline Pulse Max", "outline_pulse_max_opacity"},
    };
    const char* fill_pairs[][2] = {
        {"Show Overlay", "fill_enabled"},
        {"Overlay Colour", "fill_color"},
        {"Overlay Opacity", "fill_opacity"},
        {"Overlay Pulse", "fill_pulse_enabled"},
        {"Overlay Pulse Speed", "fill_pulse_speed"},
        {"Overlay Pulse Min", "fill_pulse_min_opacity"},
        {"Overlay Pulse Max", "fill_pulse_max_opacity"},
    };
    Array outline_pairs_array;
    for (const auto& pair : outline_pairs) {
        Array item;
        item.append(String(pair[0]));
        item.append(String(pair[1]));
        outline_pairs_array.append(item);
    }
    Array fill_pairs_array;
    for (const auto& pair : fill_pairs) {
        Array item;
        item.append(String(pair[0]));
        item.append(String(pair[1]));
        fill_pairs_array.append(item);
    }
    const Array outline_rows = block_outline_rows(controls, outline_pairs_array);
    const Array fill_rows = block_outline_rows(controls, fill_pairs_array);

    Dictionary codec;
    codec["export"] = callable_mp(this, &SettingsMenu::export_block_outline_code);
    codec["import"] = callable_mp(this, &SettingsMenu::import_block_outline_code);
    codec["refresh"] = callable_mp(this, &SettingsMenu::block_outline_refresh_controls).bind(controls);
    codec["hint"] = as_variant(outline_hint);

    Array option_section;
    option_section.append(String(""));
    option_section.append(interleave(outline_rows, fill_rows));

    Array codec_section;
    codec_section.append(String(""));
    Array empty_rows;
    codec_section.append(empty_rows);
    codec_section.append(codec);

    Array hint_section;
    hint_section.append(String(""));
    Array hint_rows;
    hint_rows.append(span_row(as_variant(outline_hint)));
    hint_section.append(hint_rows);

    Array sections;
    sections.append(option_section);
    sections.append(codec_section);
    sections.append(hint_section);
    return sections;
}

// Rows for the block outline page: [label, widget, undo], the undo restoring that
// one option.
Array SettingsMenu::block_outline_rows(const Dictionary& controls, const Array& pairs) {
    Array rows;
    for (int64_t i = 0; i < pairs.size(); ++i) {
        const Array pair = pairs[i];
        const String field = pair[1];
        Array row;
        row.append(String(pair[0]));
        row.append(controls[field]);
        row.append(callable_mp(this, &SettingsMenu::reset_block_outline_field).bind(field, controls));
        rows.append(row);
    }
    return rows;
}

void SettingsMenu::reset_block_outline_field(const String& field, const Dictionary& controls) {
    Node* node = block_outline_node();
    if (node != nullptr) {
        node->set(field, block_outline_defaults_[field]);
    }
    block_outline_refresh_controls(controls);
    schedule_save();
}

Variant SettingsMenu::block_outline_val(const String& field) {
    Node* node = block_outline_node();
    return node != nullptr ? node->get(field) : block_outline_defaults_[field];
}

void SettingsMenu::block_outline_set(const String& field, const Variant& value) {
    Node* node = block_outline_node();
    if (node != nullptr) {
        node->set(field, value);
    }
    schedule_save();
}

Variant SettingsMenu::crosshair_val(const String& field) {
    Node* node = crosshair_node();
    return node != nullptr ? node->get(field) : crosshair_defaults_[field];
}

void SettingsMenu::cross_set(const String& field, const Variant& value) {
    Node* node = crosshair_node();
    if (node != nullptr) {
        node->set(field, value);
    }
    schedule_save();
}
