#ifndef FARLANDS_GODOT_BINDINGS_UI_ART_HPP
#define FARLANDS_GODOT_BINDINGS_UI_ART_HPP

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/classes/style_box_texture.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/color.hpp>

// The interface's shared art, sliced so it can be any size. Replaces
// scripts/ui_art.gd.
//
// Godot draws a StyleBoxTexture's nine-slice corners at the texture margin's own size in
// SCREEN pixels: the margin is not multiplied by the GUI scale, so a 4-texel bevel on a
// button at scale 3 comes out 4 px wide while everything around it is three times that, a
// hairline rather than a bevel. The fix is to resample the art to the GUI scale with NEAREST
// (one texel becomes one unit, so the pixel art keeps its hard edges) and measure the
// margins in those texels. The caps then hold their size and only the middle stretches.
//
// Every method is static and bound as a static method, because the script's callers are
// still GDScript (`settings_menu.gd`, `tooltips.gd`, `liquid_texture_lab.gd`) and call it as
// `UIArt.button(scale)`. The one native caller is `wand.cpp`, which loads the script by path
// and gets a Script back.
class UIArt : public godot::Object {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates one
    GDCLASS(UIArt, godot::Object)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    static void _bind_methods();

    // `tex` resampled to the GUI scale with NEAREST, so one art texel is one unit.
    static godot::Ref<godot::Texture2D> scaled(const godot::Ref<godot::Texture2D>& tex,
                                               double ui_scale);
    // `tex` as a stylebox whose `cap_texels` corners keep their art size and whose middle
    // stretches. `tint` is the state's colour.
    static godot::Ref<godot::StyleBoxTexture> nine_slice(
        const godot::Ref<godot::Texture2D>& tex, int32_t cap_texels, double ui_scale,
        const godot::Color& tint = godot::Color(1.0, 1.0, 1.0));
    // The house button, sliced: what every button in the interface wears. The script's own
    // defaults are kept here (`tint := Color.WHITE`), so a C++ caller writes the same call
    // its GDScript peer did.
    static godot::Ref<godot::StyleBoxTexture> button(
        double ui_scale, const godot::Color& tint = godot::Color(1.0, 1.0, 1.0));
    // The dark panel the tool screens sit on, with `content_units` of padding.
    static godot::Ref<godot::StyleBoxTexture> panel(
        double ui_scale, const godot::Color& tint = godot::Color(1.0, 1.0, 1.0),
        double content_units = 8.0);
    static godot::Ref<godot::StyleBoxTexture> slider_track(double ui_scale);
    // The grabber, at the GUI scale; `tint` multiplies it, because a themed ICON cannot be
    // modulated the way a stylebox can.
    static godot::Ref<godot::Texture2D> slider_thumb(double ui_scale, double tint);
    // The house slider: the track texture, its own square thumb and none of the engine's
    // second fill behind the handle.
    static void style_slider(godot::HSlider* slider, double ui_scale);
    // A button in the house art: normal, the brighter hover, the pressed dim, a darker
    // disabled, and no focus box.
    static void style_button(godot::Button* btn, double ui_scale, const godot::Color& font_color,
                             double padding_units);
    static godot::Ref<godot::StyleBoxTexture> tooltip_panel(double ui_scale);
    // A text field that reads as a row; `track` puts the slider's track behind it instead of
    // the button bevel.
    static void style_line_edit(godot::LineEdit* edit, double ui_scale,
                                const godot::Color& font_color, bool track);
};

#endif // FARLANDS_GODOT_BINDINGS_UI_ART_HPP
