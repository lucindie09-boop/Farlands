#include "godot_bindings/ui_art.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/style_box_empty.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cmath>
#include <string>
#include <unordered_map>

using namespace godot;

namespace {

// The art, and the caps measured off it: `button.png` and `slider_button.png` are 200 x 20
// with columns 4..195 identical, `effect_background.png` is 32 x 32 with rows and columns
// 4..27 identical, and `tooltip.png` is 100 x 100 with a two-texel frame around a flat fill.
constexpr const char* kButtonTexturePath = "res://assets/textures/gui/button.png";
constexpr const char* kTooltipTexturePath = "res://assets/textures/gui/tooltip.png";
constexpr const char* kPanelTexturePath = "res://assets/textures/gui/effect_background.png";
constexpr const char* kSliderTrackPath = "res://assets/textures/gui/slider_button.png";
constexpr const char* kSliderThumbPath = "res://assets/textures/gui/slider.png";

constexpr int32_t kButtonCap = 4;
constexpr int32_t kPanelCap = 4;
constexpr int32_t kSliderCap = 4;
constexpr int32_t kTooltipCap = 2;
// The tooltip's padding, from the reference pair (a 66 x 16 text in an 82 x 32 box).
constexpr double kTooltipPad = 4.0;

double snapped(double ui_scale) {
    return std::fmax(1.0, std::round(ui_scale));
}

Ref<Texture2D> load_art(const char* path) {
    return ResourceLoader::get_singleton()->load(path);
}

// `Resource::duplicate()` answers a Ref<Resource>, so the copy has to be cast back before it
// can be drawn on. Null in, null out: a missing texture is a silent scale-through, not a crash.
Ref<Image> duplicate_image(const Ref<Image>& source) {
    if (source.is_null()) {
        return Ref<Image>();
    }
    const Ref<Resource> copy = source->duplicate();
    return Ref<Image>(Object::cast_to<Image>(copy.ptr()));
}

// One texture per (art, scale), and one thumb per (scale, tint). Settings pages build dozens
// of buttons each and a 200 x 20 image resized to scale 4 is not free; the art never changes,
// only the scale it is drawn at. Ref statics are safe at DLL load (see AGENTS.md).
std::unordered_map<std::string, Ref<Texture2D>>& scaled_cache() {
    static std::unordered_map<std::string, Ref<Texture2D>> cache;
    return cache;
}

std::unordered_map<std::string, Ref<Texture2D>>& thumb_cache() {
    static std::unordered_map<std::string, Ref<Texture2D>> cache;
    return cache;
}

} // namespace

Ref<Texture2D> UIArt::scaled(const Ref<Texture2D>& tex, double ui_scale) {
    if (tex.is_null()) {
        return Ref<Texture2D>();
    }
    const double s = snapped(ui_scale);
    const std::string key = std::string(tex->get_path().utf8().get_data()) + "@" +
                            std::to_string(static_cast<int32_t>(s));
    auto& cache = scaled_cache();
    const auto found = cache.find(key);
    if (found != cache.end()) {
        return found->second;
    }
    // A copy: get_image() hands back the texture's own Image for the whole session, so
    // resizing it in place would make the next scale resize the already-scaled art.
    const Ref<Image> source = tex->get_image();
    if (source.is_null()) {
        return tex;
    }
    Ref<Image> img = duplicate_image(source);
    if (img.is_null()) {
        return tex;
    }
    img->resize(std::max(1, static_cast<int32_t>(std::round(img->get_width() * s))),
                std::max(1, static_cast<int32_t>(std::round(img->get_height() * s))),
                Image::INTERPOLATE_NEAREST);
    Ref<Texture2D> out = ImageTexture::create_from_image(img);
    // The resampled copy is an ImageTexture, so it has no path of its own: carry the art's
    // name so a style or a probe can still say which texture it is.
    out->set_name(tex->get_path().get_file());
    cache.emplace(key, out);
    return out;
}

Ref<StyleBoxTexture> UIArt::nine_slice(const Ref<Texture2D>& tex, int32_t cap_texels,
                                       double ui_scale, const Color& tint) {
    const double s = snapped(ui_scale);
    Ref<StyleBoxTexture> box;
    box.instantiate();
    box->set_texture(scaled(tex, s));
    const float cap = static_cast<float>(static_cast<double>(cap_texels) * s);
    box->set_texture_margin(SIDE_LEFT, cap);
    box->set_texture_margin(SIDE_RIGHT, cap);
    box->set_texture_margin(SIDE_TOP, cap);
    box->set_texture_margin(SIDE_BOTTOM, cap);
    // The margins are the ART's, not padding: the label keeps the whole box, so a narrow
    // button's text lands where it did before it was sliced.
    box->set_content_margin_all(0.0F);
    box->set_modulate(tint);
    return box;
}

Ref<StyleBoxTexture> UIArt::button(double ui_scale, const Color& tint) {
    return nine_slice(load_art(kButtonTexturePath), kButtonCap, ui_scale, tint);
}

Ref<StyleBoxTexture> UIArt::panel(double ui_scale, const Color& tint, double content_units) {
    Ref<StyleBoxTexture> box = nine_slice(load_art(kPanelTexturePath), kPanelCap, ui_scale, tint);
    box->set_content_margin_all(static_cast<float>(content_units * snapped(ui_scale)));
    return box;
}

Ref<StyleBoxTexture> UIArt::slider_track(double ui_scale) {
    const Ref<Texture2D> tex = scaled(load_art(kSliderTrackPath), ui_scale);
    Ref<StyleBoxTexture> style;
    style.instantiate();
    style->set_texture(tex);
    // The track is drawn at the stylebox's minimum height (the sum of the vertical margins),
    // so with the art at its own 20 texels and the margins half its scaled height the track
    // comes out exactly 20 * scale tall. The 1-texel end caps stay 1 px, which is what keeps
    // the rounded ends from sampling past the art.
    style->set_texture_margin(SIDE_LEFT, 1.0F);
    style->set_texture_margin(SIDE_RIGHT, 1.0F);
    const float half = static_cast<float>(tex->get_height() / 2.0);
    style->set_texture_margin(SIDE_TOP, half);
    style->set_texture_margin(SIDE_BOTTOM, half);
    return style;
}

Ref<Texture2D> UIArt::slider_thumb(double ui_scale, double tint) {
    const double s = snapped(ui_scale);
    const std::string key = std::to_string(static_cast<int32_t>(s)) + "@" +
                            std::to_string(static_cast<int32_t>(std::round(tint * 100.0)));
    auto& cache = thumb_cache();
    const auto found = cache.find(key);
    if (found != cache.end()) {
        return found->second;
    }
    const Ref<Texture2D> source = load_art(kSliderThumbPath);
    const Ref<Image> pixels = source.is_valid() ? source->get_image() : Ref<Image>();
    if (pixels.is_null()) {
        return source;
    }
    Ref<Image> img = duplicate_image(pixels);
    if (img.is_null()) {
        return source;
    }
    img->resize(std::max(1, static_cast<int32_t>(std::round(img->get_width() * s))),
                std::max(1, static_cast<int32_t>(std::round(img->get_height() * s))),
                Image::INTERPOLATE_NEAREST);
    if (std::abs(tint - 1.0) > 1e-6) {
        img->convert(Image::FORMAT_RGBA8);
        for (int32_t y = 0; y < img->get_height(); ++y) {
            for (int32_t x = 0; x < img->get_width(); ++x) {
                const Color c = img->get_pixel(x, y);
                img->set_pixel(x, y,
                               Color(std::fmin(c.r * tint, 1.0), std::fmin(c.g * tint, 1.0),
                                     std::fmin(c.b * tint, 1.0), c.a));
            }
        }
    }
    Ref<Texture2D> out = ImageTexture::create_from_image(img);
    out->set_name(source->get_path().get_file());
    cache.emplace(key, out);
    return out;
}

void UIArt::style_slider(HSlider* slider, double ui_scale) {
    if (slider == nullptr) {
        return;
    }
    Ref<StyleBoxEmpty> empty;
    empty.instantiate();
    slider->add_theme_stylebox_override("slider", slider_track(ui_scale));
    slider->add_theme_stylebox_override("grabber_area", empty);
    slider->add_theme_stylebox_override("grabber_area_highlight", empty);
    slider->add_theme_icon_override("grabber", slider_thumb(ui_scale, 1.0));
    slider->add_theme_icon_override("grabber_highlight", slider_thumb(ui_scale, 1.2));
    slider->add_theme_icon_override("grabber_disabled", slider_thumb(ui_scale, 0.7));
    slider->add_theme_constant_override("grabber_offset", 0);
    slider->add_theme_constant_override("center_grabber", 0);
}

void UIArt::style_button(Button* btn, double ui_scale, const Color& font_color,
                         double padding_units) {
    if (btn == nullptr) {
        return;
    }
    const double s = snapped(ui_scale);
    const Ref<StyleBoxTexture> states[4] = {
        button(ui_scale), button(ui_scale, Color(1.2, 1.2, 1.2)),
        button(ui_scale, Color(0.75, 0.75, 0.75)), button(ui_scale, Color(0.55, 0.55, 0.55))};
    const char* names[4] = {"normal", "hover", "pressed", "disabled"};
    for (int32_t i = 0; i < 4; ++i) {
        Ref<StyleBoxTexture> box = states[i];
        if (padding_units > 0.0) {
            const float pad = static_cast<float>(padding_units * s);
            box->set_content_margin(SIDE_LEFT, pad);
            box->set_content_margin(SIDE_RIGHT, pad);
        }
        btn->add_theme_stylebox_override(names[i], box);
    }
    Ref<StyleBoxEmpty> focus;
    focus.instantiate();
    btn->add_theme_stylebox_override("focus", focus);
    const char* colors[4] = {"font_color", "font_hover_color", "font_pressed_color",
                             "font_focus_color"};
    for (const char* name : colors) {
        btn->add_theme_color_override(name, font_color);
    }
}

Ref<StyleBoxTexture> UIArt::tooltip_panel(double ui_scale) {
    const double s = snapped(ui_scale);
    Ref<StyleBoxTexture> box = nine_slice(load_art(kTooltipTexturePath), kTooltipCap, s);
    box->set_content_margin_all(static_cast<float>(kTooltipPad * s));
    return box;
}

void UIArt::style_line_edit(LineEdit* edit, double ui_scale, const Color& font_color,
                            bool track) {
    if (edit == nullptr) {
        return;
    }
    const double s = snapped(ui_scale);
    const Ref<Texture2D> art = load_art(track ? kSliderTrackPath : kButtonTexturePath);
    const int32_t cap = track ? kSliderCap : kButtonCap;
    Ref<StyleBoxTexture> normal = nine_slice(art, cap, s);
    normal->set_content_margin_all(static_cast<float>(4.0 * s));
    normal->set_content_margin(SIDE_LEFT, static_cast<float>(6.0 * s));
    normal->set_content_margin(SIDE_RIGHT, static_cast<float>(6.0 * s));
    Ref<StyleBoxTexture> focus = nine_slice(art, cap, s, Color(1.15, 1.15, 1.15));
    focus->set_content_margin_all(static_cast<float>(4.0 * s));
    focus->set_content_margin(SIDE_LEFT, static_cast<float>(6.0 * s));
    focus->set_content_margin(SIDE_RIGHT, static_cast<float>(6.0 * s));
    edit->add_theme_stylebox_override("normal", normal);
    edit->add_theme_stylebox_override("focus", focus);
    edit->add_theme_color_override("font_color", font_color);
    edit->add_theme_color_override("caret_color", font_color);
}

void UIArt::_bind_methods() {
    ClassDB::bind_static_method("UIArt", D_METHOD("scaled", "tex", "ui_scale"), &UIArt::scaled);
    ClassDB::bind_static_method("UIArt", D_METHOD("nine_slice", "tex", "cap_texels", "ui_scale",
                                                  "tint"),
                                &UIArt::nine_slice, DEFVAL(Color(1, 1, 1, 1)));
    ClassDB::bind_static_method("UIArt", D_METHOD("button", "ui_scale", "tint"), &UIArt::button,
                                DEFVAL(Color(1, 1, 1, 1)));
    ClassDB::bind_static_method("UIArt", D_METHOD("panel", "ui_scale", "tint", "content_units"),
                                &UIArt::panel, DEFVAL(Color(1, 1, 1, 1)), DEFVAL(8.0));
    ClassDB::bind_static_method("UIArt", D_METHOD("slider_track", "ui_scale"),
                                &UIArt::slider_track);
    ClassDB::bind_static_method("UIArt", D_METHOD("slider_thumb", "ui_scale", "tint"),
                                &UIArt::slider_thumb, DEFVAL(1.0));
    ClassDB::bind_static_method("UIArt", D_METHOD("style_slider", "slider", "ui_scale"),
                                &UIArt::style_slider);
    ClassDB::bind_static_method("UIArt",
                                D_METHOD("style_button", "btn", "ui_scale", "font_color",
                                         "padding_units"),
                                &UIArt::style_button, DEFVAL(Color(1, 1, 1, 1)), DEFVAL(0.0));
    ClassDB::bind_static_method("UIArt", D_METHOD("tooltip_panel", "ui_scale"),
                                &UIArt::tooltip_panel);
    ClassDB::bind_static_method("UIArt",
                                D_METHOD("style_line_edit", "edit", "ui_scale", "font_color",
                                         "track"),
                                &UIArt::style_line_edit, DEFVAL(Color(1, 1, 1, 1)), DEFVAL(false));
}
