// The settings menu's row widgets: the status hint and its timer, the buttons and
// icon buttons every page is made of, and the "Label: value" metadata the row
// handlers read. Split from settings_menu_rows.cpp, which builds the containers
// these widgets go into.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/settings_menu_internal.hpp"
#include "godot_bindings/ui_art.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/scene_tree_timer.hpp>
#include <godot_cpp/classes/style_box_texture.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/core/binder_common.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

using namespace godot;
namespace detail = settings_menu_detail;

namespace {

// UIArt's button cap, in art texels: the bevel that keeps its size when a
// stylebox is stretched to any width.
constexpr int32_t kButtonCap = 4;

int32_t px(double units, double ui_scale) {
    return static_cast<int32_t>(std::lround(units * ui_scale));
}

// A live object, not a dangling pointer: a maker page's hint can outlive its page.
bool alive(Object* object) {
    return object != nullptr && UtilityFunctions::is_instance_id_valid(object->get_instance_id());
}

}  // namespace

// The import/export (and key-conflict) status line. It is a label rather than a
// row widget, so it never takes a label of its own.
Label* SettingsMenu::make_hint_label(double u) {
    Label* hint = memnew(Label);
    hint->set_text(String());
    hint->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
    hint->set_vertical_alignment(VERTICAL_ALIGNMENT_CENTER);
    hint->set_clip_text(true);
    hint->set_custom_minimum_size(Vector2(kUnitButtonW * 2.0, kUnitButtonH) * u);
    hint->add_theme_font_override("font", detail::munro_font());
    hint->add_theme_font_size_override("font_size", px(kUnitFont, u));
    hint->add_theme_color_override("font_color", detail::hint_color());
    // A hint shows only while it has a message: an empty hint must not reserve a
    // whole row of page height.
    hint->set_meta("hint_label", true);
    hint->set_visible(false);
    return hint;
}

// The only way a hint label gets its text: it sets the message and makes the label
// visible, and hides it again when the message clears.
void SettingsMenu::set_hint_text(Label* hint, const String& text) {
    if (hint == nullptr) {
        return;
    }
    hint->set_text(text);
    hint->set_visible(text != String());
}

// A maker page's top buttons: the top of slot `row`, counting down from the title
// band, in interface units.
double SettingsMenu::maker_row_top(int32_t row, double s) {
    return (kUnitBarH + kUnitGap + row * (kUnitButtonH + kUnitGap)) * s;
}

// The bottom edge of slot `row`, counting up from the bottom margin.
double SettingsMenu::maker_slot(int32_t row, double s) {
    return -(kUnitMargin + row * (kUnitButtonH + kUnitGap)) * s;
}

// Clear a status line a few seconds after it was set, so it does not linger.
void SettingsMenu::expire_hint(Label* hint) {
    SceneTree* tree = get_tree();
    if (tree == nullptr) {
        return;
    }
    Ref<SceneTreeTimer> timer = tree->create_timer(3.0);
    timer->connect("timeout", callable_mp(this, &SettingsMenu::on_hint_expired).bind(as_variant(hint)));
}

void SettingsMenu::on_hint_expired(Label* hint) {
    if (alive(hint)) {
        set_hint_text(hint, String());
    }
}

// A title is a label in the interface font like everything else: the reference
// screen's heading is the same size as its buttons, only centred.
Label* SettingsMenu::make_title(const String& text) {
    const double s = ui_scale();
    Label* title = memnew(Label);
    title->set_text(text);
    title->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
    title->add_theme_font_override("font", detail::munro_font());
    title->add_theme_font_size_override("font_size", px(kUnitFont, s));
    title->add_theme_color_override("font_color", Color(1, 1, 1));
    title->set_anchors_preset(Control::PRESET_CENTER);
    title->set_offset(SIDE_LEFT, -200.0 * s);
    title->set_offset(SIDE_RIGHT, 200.0 * s);
    return title;
}

Button* SettingsMenu::make_button(const String& text, double width) {
    const double s = ui_scale();
    Button* button = make_widget_button(text, width);
    button->set_anchors_preset(Control::PRESET_CENTER);
    button->set_offset(SIDE_LEFT, -(width / 2.0) * s);
    button->set_offset(SIDE_RIGHT, (width / 2.0) * s);
    return button;
}

// The same button without the centre anchors, for anything a container places.
Button* SettingsMenu::make_widget_button(const String& text, double width) {
    Button* button = memnew(Button);
    button->set_text(text);
    button->set_clip_text(true);
    style_button(button, width);
    return button;
}

void SettingsMenu::style_button(godot::Button* button, double width) {
    const double s = ui_scale();
    button->add_theme_font_override("font", detail::munro_font());
    button->add_theme_font_size_override("font_size", px(kUnitFont, s));
    button->add_theme_color_override("font_color", Color(1, 1, 1));
    button->add_theme_color_override("font_hover_color", Color(1, 1, 1));
    button->add_theme_color_override("font_pressed_color", Color(1, 1, 1));
    // 9-sliced, because a row is not always the art's own 200 units wide: the 60-
    // and 180-unit widgets would otherwise squeeze the bevel to a fraction of its
    // size while the row stays 20 units tall.
    Ref<Texture2D> art = detail::button_texture();
    Ref<StyleBoxTexture> normal = UIArt::nine_slice(art, kButtonCap, s);
    Ref<StyleBoxTexture> hover = UIArt::nine_slice(art, kButtonCap, s, Color(1.2, 1.2, 1.2));
    Ref<StyleBoxTexture> pressed = UIArt::nine_slice(art, kButtonCap, s, Color(0.75, 0.75, 0.75));
    button->add_theme_stylebox_override("normal", normal);
    button->add_theme_stylebox_override("hover", hover);
    button->add_theme_stylebox_override("pressed", pressed);
    button->add_theme_stylebox_override("focus", normal);
    // A row is a fixed width, so a long label clips instead of pushing the column
    // out of line.
    button->set_clip_text(true);
    button->set_custom_minimum_size(Vector2(width, kUnitButtonH) * s);
}

// A row's reset as the square undo icon.
Button* SettingsMenu::make_undo_button() {
    return make_icon_button(detail::undo_texture());
}

// A square icon button: the texture stretched onto a `width` (== height) square,
// so the icon stays 1:1 at every GUI scale.
Button* SettingsMenu::make_icon_button(const Ref<Texture2D>& texture, double width) {
    Button* button = memnew(Button);
    button->set_text(String());
    button->set_meta("icon_w", width);
    style_icon_button(button, texture, width);
    return button;
}

void SettingsMenu::style_icon_button(Button* button, const Ref<Texture2D>& texture, double width) {
    const double s = ui_scale();
    button->add_theme_font_override("font", detail::munro_font());
    button->add_theme_font_size_override("font_size", px(kUnitFont, s));
    button->set_v_size_flags(Control::SIZE_SHRINK_CENTER);

    Ref<StyleBoxTexture> normal;
    normal.instantiate();
    normal->set_texture(texture);
    Ref<StyleBoxTexture> hover;
    hover.instantiate();
    hover->set_texture(texture);
    hover->set_modulate(Color(1.2, 1.2, 1.2));
    Ref<StyleBoxTexture> pressed;
    pressed.instantiate();
    pressed->set_texture(texture);
    pressed->set_modulate(Color(0.75, 0.75, 0.75));
    button->add_theme_stylebox_override("normal", normal);
    button->add_theme_stylebox_override("hover", hover);
    button->add_theme_stylebox_override("pressed", pressed);
    button->add_theme_stylebox_override("focus", normal);
    button->set_custom_minimum_size(Vector2(width, width) * s);
}

// "Label: value" inside the widget: the label lives in metadata, so a handler that
// updates a value never has to know the prefix.
void SettingsMenu::row_label(Control* control, const String& text) {
    control->set_meta("row_label", text);
}

void SettingsMenu::row_value(Control* control, const String& value) {
    control->set_meta("row_value", value);
    String text = value;
    const String label = String(control->get_meta("row_label", String()));
    if (label != String()) {
        text = label + String(": ") + value;
    }
    if (control->has_meta("value_label")) {
        // A slider box shows its value in a Label drawn over the track.
        Label* target =
            Object::cast_to<Label>(control->get_meta("value_label", Variant()).operator Object*());
        if (alive(target)) {
            target->set_text(text);
        }
    } else {
        control->set("text", text);
    }
}

void SettingsMenu::on_export_section(const Dictionary& codec) {
    export_section_code(codec);
}

void SettingsMenu::on_import_section(const Dictionary& codec) {
    import_section_code(codec);
}

void SettingsMenu::on_reset_section_rows(Array resets) {
    for (int64_t i = 0; i < resets.size(); i++) {
        const Callable reset = resets[i];
        reset.call();
    }
}

void SettingsMenu::on_span_visibility_changed(Control* holder, Control* control) {
    if (holder != nullptr && control != nullptr) {
        holder->set_visible(control->is_visible());
    }
}
