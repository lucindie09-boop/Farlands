// The settings menu's option widgets: sliders and their spin variants, the colour
// swatches, and the small callbacks they carry. Every one of them is a Control a
// row can place, and every one keeps the metadata the row handlers read
// (`slider`, `value_label`, `option`, `row_label`, `row_value`), because the
// pages write values through those keys and never through the widget type.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/settings_menu_internal.hpp"
#include "godot_bindings/ui_art.hpp"

#include <godot_cpp/classes/color_picker_button.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/style_box_empty.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/core/binder_common.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>

using namespace godot;
namespace detail = settings_menu_detail;

namespace {

Ref<StyleBoxEmpty> empty_style() {
    Ref<StyleBoxEmpty> style;
    style.instantiate();
    return style;
}

}  // namespace

Control* SettingsMenu::make_spin(double value, double min_value, double max_value, double step,
                                 const String& field) {
    Callable setter = callable_mp(this, &SettingsMenu::on_spin_value).bind(field, false);
    Control* control = make_slider(value, min_value, max_value, step, setter);
    control->set_meta("option", field);
    return control;
}

Control* SettingsMenu::make_spin_outline(double value, double min_value, double max_value,
                                         double step, const String& field) {
    Callable setter = callable_mp(this, &SettingsMenu::on_spin_value).bind(field, true);
    Control* control = make_slider(value, min_value, max_value, step, setter);
    control->set_meta("option", field);
    return control;
}

// The spacings the far field can be built at: a power of two that divides a
// 256-block tile, nearest to the request, ties to the smaller. The engine applies
// the same rule in `lod_snap_spacing`, which is the authority -- this one exists so
// the row shows the value the geometry is actually built at.
int32_t SettingsMenu::snap_lod_spacing(int32_t blocks) {
    const int32_t wanted = std::clamp(blocks, 2, 256);
    int32_t best = 256;
    int32_t best_gap = 256;
    int32_t spacing = 256;
    while (spacing >= 2) {
        const int32_t gap = std::abs(wanted - spacing);
        if (gap < best_gap || (gap == best_gap && spacing < best)) {
            best = spacing;
            best_gap = gap;
        }
        spacing = static_cast<int32_t>(spacing / 2);
    }
    return best;
}

Control* SettingsMenu::make_slider(double value, double min_value, double max_value, double step,
                                  const Callable& setter, const String& suffix) {
    const double s = ui_scale();
    Control* box = memnew(Control);

    HSlider* slider = memnew(HSlider);
    slider->set_anchors_preset(Control::PRESET_FULL_RECT);
    slider->set_min(min_value);
    slider->set_max(max_value);
    slider->set_step(step);
    slider->set_value(value);
    slider->set_custom_minimum_size(Vector2(0.0, kUnitButtonH * s));
    // The track is one flat stylebox: it is not what answers the pointer, so it has
    // no highlighted twin (the thumb does, below).
    slider->add_theme_stylebox_override("slider", slider_track_style());
    // Suppress the separate "grabber_area" fill: we only want one background.
    slider->add_theme_stylebox_override("grabber_area", empty_style());
    slider->add_theme_stylebox_override("grabber_area_highlight", empty_style());
    style_slider_thumb(slider);

    Label* label = memnew(Label);
    label->set_anchors_preset(Control::PRESET_FULL_RECT);
    label->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    label->add_theme_font_override("font", detail::munro_font());
    label->add_theme_font_size_override("font_size", static_cast<int32_t>(std::lround(kUnitFont * s)));
    label->add_theme_color_override("font_color", Color(1, 1, 1));
    label->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
    label->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);

    box->add_child(slider);
    box->add_child(label);
    box->set_meta("slider", as_variant(slider));
    box->set_meta("value_label", as_variant(label));
    box->set_custom_minimum_size(Vector2(0.0, kUnitButtonH * s));
    // The text is the row's label plus the value on the track, exactly like a
    // vanilla slider, and row_value keeps the label on when the value changes.
    row_value(box, format_slider_value(value, step) + suffix);

    slider->connect("value_changed",
                    callable_mp(this, &SettingsMenu::on_slider_value)
                        .bind(as_variant(box), step, suffix, setter));
    return box;
}

// The thumb, and the two states the engine swaps it for: hovering (or focusing)
// brightens the HANDLE, and an uneditable slider draws its handle from the dimmed
// icon -- the track underneath is left alone in every one of them.
void SettingsMenu::style_slider_thumb(HSlider* slider) {
    slider->add_theme_icon_override("grabber", scaled_thumb_tex());
    slider->add_theme_icon_override("grabber_highlight", scaled_thumb_tex(1.2));
    slider->add_theme_icon_override("grabber_disabled", scaled_thumb_tex(0.7));
    slider->add_theme_constant_override("grabber_offset", 0);
    // The thumb's travel span is the track's width minus the icon's own, so its
    // leftmost pixel lands on the track's leftmost at the minimum and its rightmost
    // on the track's rightmost at the maximum. Centring the icon on the value
    // instead hangs half of it off each end of the track.
    slider->add_theme_constant_override("center_grabber", 0);
}

// The slider's track and thumb are the interface's own art; UIArt owns the
// pre-scaling and the margins.
Ref<StyleBoxTexture> SettingsMenu::slider_track_style() {
    return UIArt::slider_track(ui_scale());
}

Ref<Texture2D> SettingsMenu::scaled_thumb_tex(double tint) {
    return UIArt::slider_thumb(ui_scale(), tint);
}

String SettingsMenu::format_slider_value(double value, double step) {
    int32_t decimals = 0;
    double st = step;
    while (st < 1.0 && decimals < 6) {
        st *= 10.0;
        decimals += 1;
    }
    return String::num(value, decimals);
}

ColorPickerButton* SettingsMenu::make_color(const String& field, const Color& value) {
    ColorPickerButton* picker = memnew(ColorPickerButton);
    picker->set_pick_color(value);
    picker->set_meta("option", field);
    style_button(picker, kUnitOptionW);
    add_color_caption(picker);
    picker->connect("color_changed",
                    callable_mp(this, &SettingsMenu::on_color_value).bind(field, false));
    return picker;
}

ColorPickerButton* SettingsMenu::make_color_outline(const String& field, const Color& value) {
    ColorPickerButton* picker = memnew(ColorPickerButton);
    picker->set_pick_color(value);
    picker->set_meta("option", field);
    style_button(picker, kUnitOptionW);
    add_color_caption(picker);
    picker->connect("color_changed",
                    callable_mp(this, &SettingsMenu::on_color_value).bind(field, true));
    return picker;
}

// A colour row shows its colour as the swatch and its name on top of it. The
// swatch is painted over the button's own text, so the caption is a child Label --
// outlined, because the colour underneath can be any colour at all.
void SettingsMenu::add_color_caption(ColorPickerButton* picker) {
    const double u = ui_scale();
    picker->set_text(String());
    Label* caption = memnew(Label);
    caption->set_anchors_preset(Control::PRESET_FULL_RECT);
    caption->set_offset(SIDE_LEFT, kUnitBoxPad * u);
    caption->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_LEFT);
    caption->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
    caption->add_theme_font_override("font", detail::munro_font());
    caption->add_theme_font_size_override("font_size", static_cast<int32_t>(std::lround(kUnitFont * u)));
    caption->add_theme_color_override("font_color", Color(1, 1, 1));
    caption->add_theme_color_override("font_outline_color", Color(0.0, 0.0, 0.0, 0.9));
    caption->add_theme_constant_override("outline_size",
                                        std::max(1, static_cast<int32_t>(std::lround(2.0 * u))));
    caption->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    picker->add_child(caption);
    picker->set_meta("caption_label", as_variant(caption));
}

void SettingsMenu::on_slider_value(double value, Control* box, double step, String suffix,
                                   Callable setter) {
    if (box == nullptr) {
        return;
    }
    row_value(box, format_slider_value(value, step) + suffix);
    setter.call(value);
}

void SettingsMenu::on_spin_value(double value, String field, bool outline) {
    if (outline) {
        block_outline_set(field, value);
    } else {
        cross_set(field, value);
    }
}

void SettingsMenu::on_color_value(Color color, String field, bool outline) {
    if (outline) {
        block_outline_set(field, color);
    } else {
        cross_set(field, color);
    }
}
