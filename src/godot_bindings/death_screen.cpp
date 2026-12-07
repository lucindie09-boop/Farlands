// The native death overlay: the tint, the caption and the Respawn button, all built
// in `_ready` because the screen has no art of its own in the scene.

#include "godot_bindings/death_screen.hpp"

#include <godot_cpp/classes/box_container.hpp>
#include <godot_cpp/classes/center_container.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/style_box_texture.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/callable.hpp>

#include <cmath>

using namespace godot;

namespace {

constexpr double kFallbackScale = 2.0;
// The tint is the game's own dark red at 55%: enough to read as death, faint enough
// that the world is still there behind it.
constexpr double kTintR = 0.45;

StyleBoxTexture* make_button_style(const Ref<Texture2D>& texture, double tint) {
    StyleBoxTexture* style = memnew(StyleBoxTexture);
    style->set_texture(texture);
    if (tint != 1.0) {
        style->set_modulate(Color(tint, tint, tint));
    }
    return style;
}

}  // namespace

DeathScreen::DeathScreen() {
    ResourceLoader* loader = ResourceLoader::get_singleton();
    font_ = loader->load("res://assets/fonts/munro.ttf");
    button_texture_ = loader->load("res://assets/textures/gui/button.png");
}

void DeathScreen::_bind_methods() {
    ClassDB::bind_method(D_METHOD("_ui_scale"), &DeathScreen::ui_scale);
    ClassDB::bind_method(D_METHOD("_style_button", "btn", "width"), &DeathScreen::style_button);
    ClassDB::bind_method(D_METHOD("_on_died"), &DeathScreen::on_died);
    ClassDB::bind_method(D_METHOD("_on_respawned"), &DeathScreen::on_respawned);
    ClassDB::bind_method(D_METHOD("_on_respawn_pressed"), &DeathScreen::on_respawn_pressed);

    ClassDB::bind_method(D_METHOD("get_player"), &DeathScreen::get_player);
    ClassDB::bind_method(D_METHOD("get_title"), &DeathScreen::get_title);
    ClassDB::bind_method(D_METHOD("get_button"), &DeathScreen::get_button);
}

double DeathScreen::ui_scale() const {
    Node* ui_scale = get_node_or_null("/root/UIScale");
    if (ui_scale == nullptr) {
        return kFallbackScale;
    }
    return static_cast<double>(ui_scale->get("value"));
}

void DeathScreen::_ready() {
    set_visible(false);
    set_mouse_filter(Control::MOUSE_FILTER_STOP);
    // Nearest, as every other menu here sets on its root: the button art is pixel
    // art and the canvas default is LINEAR, which blurs it as soon as it is scaled.
    set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);

    ColorRect* bg = memnew(ColorRect);
    bg->set_color(Color(kTintR, 0.0, 0.0, 0.55));
    bg->set_anchors_preset(Control::PRESET_FULL_RECT);
    bg->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    add_child(bg);

    const double scale = ui_scale();

    VBoxContainer* box = memnew(VBoxContainer);
    box->set_anchors_preset(Control::PRESET_CENTER);
    box->set_h_grow_direction(Control::GROW_DIRECTION_BOTH);
    box->set_v_grow_direction(Control::GROW_DIRECTION_BOTH);
    box->set_alignment(BoxContainer::ALIGNMENT_CENTER);
    box->add_theme_constant_override("separation",
                                     static_cast<int32_t>(std::round(12 * scale)));
    add_child(box);

    title_ = memnew(Label);
    title_->set_text("You died!");
    title_->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
    title_->add_theme_font_override("font", font_);
    title_->add_theme_font_size_override("font_size", static_cast<int32_t>(std::round(24 * scale)));
    title_->add_theme_color_override("font_color", Color(1, 1, 1));
    title_->add_theme_color_override("font_shadow_color", Color(0, 0, 0, 0.6));
    title_->add_theme_constant_override("shadow_offset_x", static_cast<int32_t>(scale));
    title_->add_theme_constant_override("shadow_offset_y", static_cast<int32_t>(scale));
    box->add_child(title_);

    button_ = memnew(Button);
    button_->set_text("Respawn");
    button_->connect("pressed", Callable(this, "_on_respawn_pressed"));
    style_button(button_, 200.0);
    CenterContainer* center = memnew(CenterContainer);
    center->add_child(button_);
    box->add_child(center);

    player_ = get_node_or_null("/root/Main/Player");
    if (player_ != nullptr) {
        player_->connect("died", Callable(this, "_on_died"));
        player_->connect("respawned", Callable(this, "_on_respawned"));
    }
}

void DeathScreen::style_button(Button* button, double width) {
    const double scale = ui_scale();
    button->add_theme_font_override("font", font_);
    button->add_theme_font_size_override("font_size", static_cast<int32_t>(8 * scale));
    button->add_theme_color_override("font_color", Color(1, 1, 1));
    button->add_theme_color_override("font_hover_color", Color(1, 1, 1));
    button->add_theme_color_override("font_pressed_color", Color(1, 1, 1));
    StyleBoxTexture* normal = make_button_style(button_texture_, 1.0);
    StyleBoxTexture* hover = make_button_style(button_texture_, 1.2);
    StyleBoxTexture* pressed = make_button_style(button_texture_, 0.75);
    button->add_theme_stylebox_override("normal", normal);
    button->add_theme_stylebox_override("hover", hover);
    button->add_theme_stylebox_override("pressed", pressed);
    button->add_theme_stylebox_override("focus", normal);
    button->set_custom_minimum_size(Vector2(width, 20) * scale);
}

void DeathScreen::on_died() {
    set_visible(true);
}

void DeathScreen::on_respawned() {
    set_visible(false);
}

void DeathScreen::on_respawn_pressed() {
    if (player_ != nullptr) {
        player_->call("respawn");
    }
}
