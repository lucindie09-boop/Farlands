// The two maker pages' palettes. Both pages paint themselves around a live 3D
// canvas, so they cannot wear the settings pages' dark boxes: they are white in
// light mode and near-black in dark mode, and every control on them -- the
// colour wheel, the line eddit, the buttons -- has to be re-tinted when the mode
// flips. Dark mode is the skin maker's one setting and the block maker shares
// it, which is why both palettes read the same flag.
//
// Two things here are worth knowing:
//  - the buttons still wear the house bevel, because that art is neutral grey
//    and it is the LABEL that has to carry the contrast on the page's ink;
//  - a toggle is ON or OFF, not held down, so it must not wear the pressed dim
//    just because it is on -- its label says which mode it is in instead.

#include "godot_bindings/settings_menu.hpp"

#include "godot_bindings/settings_menu_internal.hpp"
#include "godot_bindings/ui_art.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/color_picker.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/style_box_empty.hpp>
#include <godot_cpp/classes/style_box_flat.hpp>
#include <godot_cpp/classes/theme.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/string.hpp>

using namespace godot;

namespace {

// The two pages' ink, by mode: the page's background, its text, the colour a
// hovered control takes and the dimmer ink the hints and captions use.
struct Palette {
    Color bg;
    Color fg;
    Color hover;
    Color hint;
};

Palette palette_for(bool dark) {
    if (dark) {
        return {Color(0.08, 0.08, 0.1), Color(1, 1, 1, 1), Color(0.72, 0.72, 0.72, 1),
                Color(0.75, 0.75, 0.75, 1)};
    }
    return {Color(1, 1, 1, 1), Color(0, 0, 0, 1), Color(0.35, 0.35, 0.35, 1),
            Color(0.2, 0.2, 0.2, 1)};
}

// The states a themed ColorPicker looks its text and icons up in, and the ones
// that take the hover colour instead of the ink.
const char* const kPickerStates[] = {"font_hover_color",   "font_pressed_color",
                                     "font_focus_color",   "icon_normal_color",
                                     "icon_hover_color",   "icon_pressed_color",
                                     "icon_focus_color"};

bool is_active_state(const String& state) {
    return state.contains("hover") || state.contains("pressed") || state.contains("focus");
}

// A mode switch's label names the mode it switches TO, so one press either way.
String mode_label_for(bool dark) {
    return dark ? String("LIGHT MODE") : String("DARK MODE");
}

}  // namespace

void SettingsMenu::apply_skin_palette() {
    const double s = ui_scale();
    const bool dark = skin_dark_mode_;
    const Palette ink = palette_for(dark);

    if (skin_bg_ != nullptr) {
        skin_bg_->set_color(ink.bg);
    }
    if (skin_title_ != nullptr) {
        skin_title_->add_theme_color_override("font_color", ink.fg);
    }
    if (skin_hex_ != nullptr) {
        skin_hex_->add_theme_color_override("font_color", ink.fg);
    }
    if (skin_hint_ != nullptr) {
        skin_hint_->add_theme_color_override("font_color", ink.hint);
    }
    if (skin_noise_label_ != nullptr) {
        skin_noise_label_->add_theme_color_override("font_color", ink.hint);
    }
    // The value label is not tinted with the page: it sits on the slider's track,
    // which is the house grey in both modes, so it stays white.
    if (skin_picker_ != nullptr) {
        skin_picker_->set_theme(make_picker_theme(s, dark));
        tint_picker_internals(skin_picker_, ink.fg, ink.hover);
    }
    if (skin_toggle_ != nullptr) {
        skin_toggle_->set_text(mode_label_for(skin_dark_mode_));
        style_skin_button(skin_toggle_, ink.fg, dark);
    }
    if (skin_uv_toggle_ != nullptr) {
        style_skin_button(skin_uv_toggle_, ink.fg, dark);
    }
    if (skin_undo_btn_ != nullptr) {
        style_skin_button(skin_undo_btn_, ink.fg, dark);
    }
    if (skin_tool_btn_ != nullptr) {
        style_skin_button(skin_tool_btn_, ink.fg, dark);
    }
    if (skin_save_btn_ != nullptr) {
        style_skin_button(skin_save_btn_, ink.fg, dark);
    }
    if (skin_load_btn_ != nullptr) {
        style_skin_button(skin_load_btn_, ink.fg, dark);
    }
    if (skin_name_edit_ != nullptr) {
        skin_name_edit_->add_theme_color_override("font_color", ink.fg);
        skin_name_edit_->add_theme_color_override("caret_color", ink.fg);
        skin_name_edit_->add_theme_color_override("placeholder_font_color", ink.hint);
        UIArt::style_line_edit(skin_name_edit_, s, ink.fg, true);
        skin_name_edit_->add_theme_color_override("placeholder_font_color", ink.hint);
    }
}

void SettingsMenu::apply_block_palette() {
    const double s = ui_scale();
    const bool dark = skin_dark_mode_;
    // The block page reuses the skin page's dark-mode setting, and with it the
    // same two-tone palette.
    const Palette ink = palette_for(dark);

    if (block_bg_ != nullptr) {
        block_bg_->set_color(ink.bg);
    }
    if (block_title_ != nullptr) {
        block_title_->add_theme_color_override("font_color", ink.fg);
    }
    if (block_hex_ != nullptr) {
        block_hex_->add_theme_color_override("font_color", ink.fg);
    }
    if (block_hint_ != nullptr) {
        block_hint_->add_theme_color_override("font_color", ink.hint);
    }
    if (block_picker_ != nullptr) {
        block_picker_->set_theme(make_picker_theme(s, dark));
        tint_picker_internals(block_picker_, ink.fg, ink.hover);
    }
    if (block_dark_toggle_ != nullptr) {
        block_dark_toggle_->set_text(mode_label_for(dark));
        style_skin_button(block_dark_toggle_, ink.fg, dark);
    }
    if (block_uv_toggle_ != nullptr) {
        style_skin_button(block_uv_toggle_, ink.fg, dark);
    }
    if (block_noise_label_ != nullptr) {
        block_noise_label_->add_theme_color_override("font_color", ink.hint);
    }
    if (block_name_edit_ != nullptr) {
        UIArt::style_line_edit(block_name_edit_, s, ink.fg, true);
        block_name_edit_->add_theme_color_override("placeholder_font_color", ink.hint);
    }
    // Update button colors
    Button* buttons[] = {block_undo_btn_, block_tool_btn_, block_save_btn_, block_load_btn_};
    for (Button* button : buttons) {
        if (button != nullptr) {
            style_skin_button(button, ink.fg, dark);
        }
    }
}

void SettingsMenu::style_skin_button(Button* button, const Color& fg, bool dark) {
    (void)dark;
    if (button == nullptr) {
        return;
    }
    UIArt::style_button(button, ui_scale(), fg, 0.0);
    button->add_theme_color_override("font_disabled_color",
                                     fg.lerp(Color(0.5, 0.5, 0.5), 0.6));
    // A switch is ON or OFF, not held down: wearing the pressed dim just because
    // it is on reads as a different colour from the buttons beside it.
    if (button->is_toggle_mode()) {
        button->add_theme_stylebox_override("pressed", UIArt::button(ui_scale()));
    }
}

Ref<Theme> SettingsMenu::make_picker_theme(double s, bool dark) {
    Ref<Theme> theme = memnew(Theme);
    theme->set_default_font(settings_menu_detail::munro_font());
    theme->set_default_font_size(int(kUnitFont * s));
    const Color fg = dark ? Color(1, 1, 1, 1) : Color(0, 0, 0, 1);
    const Color hover = dark ? Color(0.72, 0.72, 0.72, 1) : Color(0.35, 0.35, 0.35, 1);

    // The ColorPicker's internals are C++-built (inaccessible child controls), so
    // colour lookups happen under its own "ColorPicker" theme type -- set the
    // items there and on the fallback types too.
    const char* const types[] = {"ColorPicker", "Label", "Button", "LineEdit"};
    for (const char* type_name : types) {
        theme->set_color("font_color", type_name, fg);
        theme->set_color("icon_color", type_name, fg);
        for (const char* state : kPickerStates) {
            const Color color = is_active_state(state) ? hover : fg;
            theme->set_color(state, type_name, color);
        }
    }

    Ref<StyleBoxFlat> swatch = memnew(StyleBoxFlat);
    swatch->set_bg_color(dark ? Color(0.15, 0.15, 0.18) : Color(1, 1, 1, 1));
    swatch->set_border_color(fg);
    swatch->set_border_width_all(1);
    swatch->set_corner_radius_all(2);
    const char* const states[] = {"normal", "hover", "pressed"};
    for (const char* state : states) {
        theme->set_stylebox(state, "Button", swatch);
    }
    theme->set_stylebox("focus", "Button", memnew(StyleBoxEmpty));
    return theme;
}

void SettingsMenu::tint_picker_internals(Node* node, const Color& fg, const Color& hover) {
    if (node == nullptr) {
        return;
    }
    const Array children = node->get_children(true);
    for (int32_t i = 0; i < children.size(); ++i) {
        Node* child = Object::cast_to<Node>(children[i]);
        if (child == nullptr) {
            continue;
        }
        Button* button = Object::cast_to<Button>(child);
        if (button != nullptr) {
            button->add_theme_color_override("font_color", fg);
            button->add_theme_color_override("icon_color", fg);
            for (const char* state : kPickerStates) {
                button->add_theme_color_override(
                    state, is_active_state(state) ? hover : fg);
            }
        }
        tint_picker_internals(child, fg, hover);
    }
}
