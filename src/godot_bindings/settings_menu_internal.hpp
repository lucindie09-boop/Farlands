#ifndef FARLANDS_GODOT_BINDINGS_SETTINGS_MENU_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_SETTINGS_MENU_INTERNAL_HPP

#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/variant/variant.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/color.hpp>

// The settings menu's shared resources and colours, in one place because every
// page file of the class draws with them. A constant that is a godot-cpp type
// cannot be a namespace-scope static (its constructor runs before the extension
// interface exists), so each one is a function-local static behind an accessor.
namespace settings_menu_detail {

// The resources the menu loads once and every page shares.
godot::Ref<godot::Font> munro_font();
godot::Ref<godot::Texture2D> button_texture();
godot::Ref<godot::Texture2D> button_square_texture();
godot::Ref<godot::Texture2D> undo_texture();
godot::Ref<godot::Texture2D> export_texture();
godot::Ref<godot::Texture2D> import_texture();
godot::Ref<godot::Texture2D> settings_texture();
godot::Ref<godot::Texture2D> slider_track_texture();
godot::Ref<godot::Texture2D> slider_thumb_texture();
godot::Ref<godot::Shader> section_shadow_shader();
godot::Ref<godot::Shader> panel_vignette_shader();

// The reference screen's colours. Each is a function, not a global, for the
// reason above: `godot::Color` is a Variant too.
inline godot::Color box_color() { return {0.05F, 0.06F, 0.08F, 0.75F}; }
inline godot::Color box_border_color() { return {0.32F, 0.35F, 0.4F, 0.9F}; }
inline godot::Color card_color() { return {0.05F, 0.06F, 0.08F, 0.85F}; }
inline godot::Color card_desc_color() { return {0.62F, 0.66F, 0.72F}; }
inline godot::Color heading_color() { return {0.38F, 0.85F, 0.78F}; }
inline godot::Color category_color() { return {0.92F, 0.94F, 0.97F}; }
inline godot::Color scroll_track_color() { return {0.0F, 0.0F, 0.0F, 0.45F}; }
inline godot::Color scroll_grabber_color() { return {0.78F, 0.8F, 0.85F, 0.9F}; }
inline godot::Color hint_color() { return {1.0F, 0.7F, 0.3F}; }

// A node as a Variant. `Variant(node)` is a trap: godot-cpp also has a bool
// overload and a `T*` converts to `bool` more cheaply than to `const Object*`,
// so a raw node pointer stored that way becomes `true` -- every row's control in
// the settings page was one. This takes a `const Object*` exactly, so the
// pointer overload is the only candidate.
template <typename T>
inline godot::Variant as_variant(T* object) {
    return godot::Variant(static_cast<const godot::Object*>(object));
}

// Whether `object` still exists. `UtilityFunctions::is_instance_valid` is not in
// godot-cpp, so every "is this node still alive" test goes through the instance id.
inline bool object_valid(const godot::Object* object) {
    return object != nullptr &&
           godot::UtilityFunctions::is_instance_id_valid(object->get_instance_id());
}

// The day-horizon variants listed in the Day Horizon picker's tooltip.
const char* const* day_horizon_variants(int32_t* out_count);

}  // namespace settings_menu_detail

using settings_menu_detail::as_variant;
using settings_menu_detail::object_valid;

#endif  // FARLANDS_GODOT_BINDINGS_SETTINGS_MENU_INTERNAL_HPP
