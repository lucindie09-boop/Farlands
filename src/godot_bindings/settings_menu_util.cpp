// The settings menu's shared resources: one loader for the fonts, textures and
// shaders every settings page draws with, so a page file only names them.

#include "godot_bindings/settings_menu_internal.hpp"

#include <godot_cpp/classes/resource_loader.hpp>

using namespace godot;

namespace settings_menu_detail {

namespace {

Ref<Resource> load_once(const char* path) {
    return ResourceLoader::get_singleton()->load(path);
}

}  // namespace

Ref<Font> munro_font() {
    static Ref<Font> font = load_once("res://assets/fonts/munro.ttf");
    return font;
}

Ref<Texture2D> button_texture() {
    static Ref<Texture2D> texture = load_once("res://assets/textures/gui/button.png");
    return texture;
}

Ref<Texture2D> button_square_texture() {
    static Ref<Texture2D> texture = load_once("res://assets/textures/gui/button_square.png");
    return texture;
}

Ref<Texture2D> undo_texture() {
    static Ref<Texture2D> texture = load_once("res://assets/textures/gui/undo_button.png");
    return texture;
}

Ref<Texture2D> export_texture() {
    static Ref<Texture2D> texture = load_once("res://assets/textures/gui/export_button.png");
    return texture;
}

Ref<Texture2D> import_texture() {
    static Ref<Texture2D> texture = load_once("res://assets/textures/gui/import_button.png");
    return texture;
}

Ref<Texture2D> settings_texture() {
    static Ref<Texture2D> texture = load_once("res://assets/textures/gui/settings_button.png");
    return texture;
}

Ref<Texture2D> slider_track_texture() {
    static Ref<Texture2D> texture = load_once("res://assets/textures/gui/slider_button.png");
    return texture;
}

Ref<Texture2D> slider_thumb_texture() {
    static Ref<Texture2D> texture = load_once("res://assets/textures/gui/slider.png");
    return texture;
}

Ref<Shader> section_shadow_shader() {
    static Ref<Shader> shader = load_once("res://assets/shaders/section_shadow.gdshader");
    return shader;
}

Ref<Shader> panel_vignette_shader() {
    static Ref<Shader> shader = load_once("res://assets/shaders/inventory_vignette.gdshader");
    return shader;
}

const char* const* day_horizon_variants(int32_t* out_count) {
    static const char* const variants[] = {"ff1212", "1b9131", "1b7b91", "28de0e", "5beac5"};
    if (out_count != nullptr) {
        *out_count = 5;
    }
    return variants;
}

}  // namespace settings_menu_detail
