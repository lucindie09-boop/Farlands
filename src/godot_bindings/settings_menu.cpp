// The settings menu's lifecycle, its settings file and the world it reads. The
// pages themselves are in settings_menu_pages.cpp and its siblings; the frame they
// hang on is settings_menu_frame*.cpp.

#include "godot_bindings/settings_menu.hpp"

#include "godot_bindings/player_controller.hpp"
#include "godot_bindings/settings_menu_internal.hpp"

#include <godot_cpp/classes/config_file.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/input_map.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/timer.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/binder_common.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <iterator>

using namespace godot;
namespace detail = settings_menu_detail;

namespace {

constexpr double kTau = 6.28318530717958647692;

struct ControlBinding {
    const char* action;
    const char* label;
};

// Actions exposed on the CONTROLS page. The engine keeps the pristine project
// defaults as the per-row reset target; runtime rebinding swaps InputMap events.
constexpr ControlBinding kControlBindings[] = {
    {"move_forward", "Walk Forward"},
    {"move_back", "Walk Back"},
    {"move_left", "Strafe Left"},
    {"move_right", "Strafe Right"},
    {"jump", "Jump"},
    {"sprint", "Sprint"},
    {"sneak", "Sneak"},
    {"mouse_click_left", "Break / Attack"},
    {"mouse_click_right", "Place / Use"},
    {"fly_toggle", "Toggle Flight"},
    {"toggle_inventory", "Inventory"},
    {"drop_item", "Drop Item (Ctrl: whole stack)"},
    {"toggle_chat", "Chat"},
    {"toggle_third_person", "Third Person"},
};
constexpr int32_t kControlBindingCount =
    static_cast<int32_t>(std::size(kControlBindings));

// A node a page may outlive: a freed object's id is no longer valid, and the
// pointer it left in a dictionary must never be used.
bool alive(const Object* object) {
    return object != nullptr &&
           UtilityFunctions::is_instance_id_valid(static_cast<int64_t>(object->get_instance_id()));
}

}  // namespace

int32_t SettingsMenu::control_binding_count() {
    return kControlBindingCount;
}

const char* SettingsMenu::control_binding_action(int32_t index) {
    return index >= 0 && index < kControlBindingCount ? kControlBindings[index].action : "";
}

const char* SettingsMenu::control_binding_label(int32_t index) {
    return index >= 0 && index < kControlBindingCount ? kControlBindings[index].label : "";
}

SettingsMenu::SettingsMenu() {
    // Every reset target the settings file stores, in the script's own order: the
    // keys are the file's keys, so an entry's name is the name on the page.
    block_outline_defaults_["outline_enabled"] = true;
    block_outline_defaults_["outline_color"] = Color(0, 0, 0, 1);
    block_outline_defaults_["outline_thickness"] = 0.1;
    block_outline_defaults_["outline_opacity"] = 1.0;
    block_outline_defaults_["outline_pulse_enabled"] = false;
    block_outline_defaults_["outline_pulse_speed"] = 2.0;
    block_outline_defaults_["outline_pulse_min_opacity"] = 0.3;
    block_outline_defaults_["outline_pulse_max_opacity"] = 1.0;
    block_outline_defaults_["fill_enabled"] = false;
    block_outline_defaults_["fill_color"] = Color(0.0, 0.0, 0.0, 1.0);
    block_outline_defaults_["fill_opacity"] = 0.3;
    block_outline_defaults_["fill_pulse_enabled"] = false;
    block_outline_defaults_["fill_pulse_speed"] = 2.0;
    block_outline_defaults_["fill_pulse_min_opacity"] = 0.1;
    block_outline_defaults_["fill_pulse_max_opacity"] = 0.5;
    block_outline_defaults_["reach_distance"] = 5.0;

    crosshair_defaults_["cross_enabled"] = true;
    crosshair_defaults_["cross_length"] = 9.0;
    crosshair_defaults_["cross_thickness"] = 2.0;
    crosshair_defaults_["cross_opacity"] = 1.0;
    crosshair_defaults_["cross_spacing"] = 0.0;
    crosshair_defaults_["top_line_enabled"] = true;
    crosshair_defaults_["cross_color"] = Color(1, 1, 1, 1);
    crosshair_defaults_["cross_rotation"] = 0.0;
    crosshair_defaults_["cross_contrast"] = true;
    crosshair_defaults_["dot_enabled"] = false;
    crosshair_defaults_["dot_size"] = 3.0;
    crosshair_defaults_["dot_opacity"] = 1.0;
    crosshair_defaults_["dot_color"] = Color(1, 1, 1, 1);
    crosshair_defaults_["dot_rotation"] = 0.0;
    crosshair_defaults_["dot_contrast"] = false;
    crosshair_defaults_["cross_dot_collision"] = true;
}

void SettingsMenu::_bind_methods() {
    ClassDB::bind_method(D_METHOD("step", "delta"), &SettingsMenu::step);
    ClassDB::bind_method(D_METHOD("_open"), &SettingsMenu::open);
    ClassDB::bind_method(D_METHOD("_close"), &SettingsMenu::close);
    ClassDB::bind_method(D_METHOD("open"), &SettingsMenu::open);
    ClassDB::bind_method(D_METHOD("close"), &SettingsMenu::close);
    ClassDB::bind_method(D_METHOD("open_tools_page"), &SettingsMenu::open_tools_page);
    ClassDB::bind_method(D_METHOD("_show_page", "page_name"), &SettingsMenu::show_page);
    ClassDB::bind_method(D_METHOD("show_page", "page_name"), &SettingsMenu::show_page);
    ClassDB::bind_method(D_METHOD("_ui_scale"), &SettingsMenu::ui_scale);
    ClassDB::bind_method(D_METHOD("_page_title", "page"), &SettingsMenu::page_title);
    ClassDB::bind_method(D_METHOD("_save_settings"), &SettingsMenu::save_settings);
    ClassDB::bind_method(D_METHOD("_load_settings"), &SettingsMenu::load_settings);
    ClassDB::bind_method(D_METHOD("_build_sky_sections"), &SettingsMenu::build_sky_sections);
    ClassDB::bind_method(D_METHOD("_crosshair_val", "field"), &SettingsMenu::crosshair_val);
    ClassDB::bind_method(D_METHOD("_block_outline_val", "field"), &SettingsMenu::block_outline_val);
    ClassDB::bind_method(D_METHOD("_import_shaders_code", "code"),
                         &SettingsMenu::import_shaders_code);
    ClassDB::bind_method(D_METHOD("_export_shaders_code"), &SettingsMenu::export_shaders_code);
    ClassDB::bind_method(D_METHOD("_import_lighting_code", "code"),
                         &SettingsMenu::import_lighting_code);
    ClassDB::bind_method(D_METHOD("_export_lighting_code"), &SettingsMenu::export_lighting_code);
    ClassDB::bind_method(D_METHOD("_import_render_code", "code"), &SettingsMenu::import_render_code);
    ClassDB::bind_method(D_METHOD("_export_render_code"), &SettingsMenu::export_render_code);
    ClassDB::bind_method(D_METHOD("_decode_section_code", "code", "prefix", "payload_size",
                                  "max_version"),
                         &SettingsMenu::decode_section_code, DEFVAL(1));
    ClassDB::bind_static_method("SettingsMenu", D_METHOD("_format_cs_code", "prefix", "encoded"),
                                &SettingsMenu::format_cs_code);
    ClassDB::bind_static_method("SettingsMenu", D_METHOD("_base32_encode", "data"),
                                &SettingsMenu::base32_encode);
    ClassDB::bind_static_method("SettingsMenu",
                                D_METHOD("_pack_float16", "value", "min_val", "max_val",
                                         "scale_factor"),
                                &SettingsMenu::pack_float16);

    ClassDB::bind_method(D_METHOD("get_is_open"), &SettingsMenu::get_is_open);
    ClassDB::bind_method(D_METHOD("set_is_open", "open"), &SettingsMenu::set_is_open);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "is_open"), "set_is_open", "get_is_open");
    ClassDB::bind_method(D_METHOD("get_current_page"), &SettingsMenu::get_current_page);
    ClassDB::bind_method(D_METHOD("set_current_page", "page"), &SettingsMenu::set_current_page);
    ADD_PROPERTY(PropertyInfo(Variant::STRING, "_current_page"), "set_current_page",
                 "get_current_page");
    ClassDB::bind_method(D_METHOD("get_pages"), &SettingsMenu::get_pages);
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_pages"), "", "get_pages");
}

void SettingsMenu::_ready() {
    set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
    // The scrim the world shows through: black at the inventory's own 35%, and the
    // one node that swallows clicks, so nothing behind the menu can be pressed while
    // it is up.
    bg_ = memnew(ColorRect);
    bg_->set_color(Color(0.0, 0.0, 0.0, kPanelDimAlpha));
    bg_->set_anchors_preset(Control::PRESET_FULL_RECT);
    bg_->set_mouse_filter(Control::MOUSE_FILTER_STOP);
    add_child(bg_);
    // The same vignette the inventory drops over its scrim, at its own two numbers:
    // a soft darkening of the outer band, so the corners settle without a visible
    // ring. Added before any page, so every page draws over it.
    vignette_ = memnew(ColorRect);
    vignette_->set_name("MenuVignette");
    vignette_->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    vignette_->set_anchors_preset(Control::PRESET_FULL_RECT);
    Ref<ShaderMaterial> vignette_material;
    vignette_material.instantiate();
    vignette_material->set_shader(detail::panel_vignette_shader());
    vignette_material->set_shader_parameter("vignette_start", kPanelVignetteStart);
    vignette_material->set_shader_parameter("vignette_alpha", kPanelVignetteAlpha);
    vignette_->set_material(vignette_material);
    add_child(vignette_);

    // Every reset target, harvested before a saved file can overwrite any of it: the
    // page's reset buttons restore what the world was started with, not what the last
    // session left behind.
    default_gui_scale_ = global_scale();
    if (Node* const chunks = chunk_manager()) {
        default_day_sky_ = chunks->call("get_day_sky_color");
        default_night_sky_ = chunks->call("get_night_sky_color");
        default_day_zenith_ = chunks->call("get_day_zenith_color");
        default_night_zenith_ = chunks->call("get_night_zenith_color");
        default_day_horizon_ = chunks->call("get_day_horizon_color");
        default_night_horizon_ = chunks->call("get_night_horizon_color");
        default_render_distance_ = static_cast<int32_t>(chunks->call("get_render_distance"));
        default_lod_distance_ = static_cast<int32_t>(chunks->call("get_lod_distance"));
        default_lod_detail_ = static_cast<double>(chunks->call("get_lod_detail_level"));
        default_far_lod_distance_ = static_cast<int32_t>(chunks->call("get_far_lod_distance"));
        default_far_lod_detail_ = static_cast<double>(chunks->call("get_far_lod_detail_level"));
        default_lod_grid_enabled_ = static_cast<bool>(chunks->call("get_lod_grid_enabled"));
        default_lod_grid_spacing_ = static_cast<int32_t>(chunks->call("get_lod_grid_spacing"));
        default_lod_grid_outer_ = static_cast<int32_t>(chunks->call("get_lod_grid_outer_rings"));
        default_contrast_ = static_cast<double>(chunks->call("get_contrast"));
        default_saturation_ = static_cast<double>(chunks->call("get_saturation"));
        default_ao_color_ = static_cast<Color>(chunks->call("get_ao_color"));
        default_ao_strength_ = static_cast<double>(chunks->call("get_ao_strength"));
        default_darkness_color_ = static_cast<Color>(chunks->call("get_darkness_color"));
        default_smooth_lighting_ = static_cast<bool>(chunks->call("get_smooth_lighting"));
        // fog_mode is not harvested: the reference number is the default for reset.
        default_mipmaps_enabled_ = static_cast<bool>(chunks->call("get_mipmaps_enabled"));
        default_mipmap_bias_ = static_cast<double>(chunks->call("get_mipmap_bias"));
        default_textures_enabled_ = static_cast<bool>(chunks->call("get_textures_enabled"));
        default_compression_enabled_ = static_cast<bool>(chunks->call("get_compression_enabled"));
    }
    if (cloud_layer_node() != nullptr) {
        default_day_cloud_ = cloud_day_color();
        default_night_cloud_ = cloud_night_color();
        default_cloud_layers_ = cloud_layers_value();
        default_cloud_spacing_ = cloud_spacing_value();
    }
    default_msaa_3d_ = static_cast<int32_t>(get_viewport()->get_msaa_3d());
    if (Node* const fps = fps_counter_node()) {
        default_fps_counter_interval_ = static_cast<double>(fps->get("update_interval"));
    }
    fps_counter_interval_ = default_fps_counter_interval_;
    if (Node* const crosshair = crosshair_node()) {
        const Array keys = crosshair_defaults_.keys();
        for (int32_t i = 0; i < keys.size(); ++i) {
            crosshair_defaults_[keys[i]] = crosshair->get(keys[i]);
        }
    }
    if (Node* const outline = block_outline_node()) {
        const Array keys = block_outline_defaults_.keys();
        for (int32_t i = 0; i < keys.size(); ++i) {
            block_outline_defaults_[keys[i]] = outline->get(keys[i]);
        }
    }
    // Snapshot each controls action's pristine project.godot bindings BEFORE any
    // saved overrides are applied, so the page's reset buttons always return to
    // the real defaults no matter what happened this session.
    for (int32_t i = 0; i < kControlBindingCount; ++i) {
        const String action = String(kControlBindings[i].action);
        const Array events = InputMap::get_singleton()->action_get_events(action);
        controls_defaults_[action] = events.duplicate();
    }
    load_settings();
    Engine::get_singleton()->set_max_fps(fps_cap_);
    apply_fps_counter_interval();
    hide();
}

void SettingsMenu::_exit_tree() {
    save_settings();
}

void SettingsMenu::_process(double delta) {
    // A page of sliders for a shader that is switched off changes nothing you can
    // see, so that page's title breathes - darker and back, slowly.
    title_pulse_ += delta;
    pulse_shader_titles();
}

void SettingsMenu::pulse_shader_titles() {
    if (shader_page_titles_.is_empty()) {
        return;
    }
    const double wave = 0.5 + 0.5 * std::sin(kTau * kTitlePulseHz * title_pulse_);
    const double shade = kTitlePulseLow + (1.0 - kTitlePulseLow) * wave;
    Node* const overlay = shader_overlay_node();
    const Array keys = shader_page_titles_.keys();
    for (int32_t i = 0; i < keys.size(); ++i) {
        Label* const title = Object::cast_to<Label>(shader_page_titles_[keys[i]]);
        if (!alive(title)) {
            continue;
        }
        const String page_name = keys[i];
        const String id = page_name.trim_prefix("shader_");
        const bool on = overlay != nullptr && static_cast<bool>(overlay->call("is_enabled", id));
        title->add_theme_color_override("font_color",
                                        on ? Color(1.0, 1.0, 1.0) : Color(shade, shade, shade));
    }
}

void SettingsMenu::_input(const Ref<InputEvent>& event) {
    if (is_open_ && !capturing_action_.is_empty()) {
        // A binding capture is waiting: swallow the next key/button press (or
        // escape to cancel) so it neither closes the menu nor leaks to gameplay.
        if (capture_binding(event)) {
            get_viewport()->set_input_as_handled();
            return;
        }
    }
    if (event.is_null() || !event->is_action_pressed("ui_cancel")) {
        return;
    }
    if (get_viewport()->is_input_handled()) {
        return;
    }
    if (is_open_) {
        const String back = back_page_for(current_page_);
        if (back.is_empty()) {
            close();
        } else {
            show_page(back);
        }
        get_viewport()->set_input_as_handled();
        return;
    }
    // `settings_open` is the flag every overlay that takes the mouse sets, so it is
    // how the pause menu knows another one (the lab, the title's panels) owns Escape.
    PlayerController* const player = Object::cast_to<PlayerController>(player_controller());
    const bool other_owns_escape =
        player != nullptr &&
        (player->is_chat_open() || player->is_inventory_open() ||
         player->is_table_menu_open() || player->is_settings_open());
    if (!other_owns_escape) {
        open();
        get_viewport()->set_input_as_handled();
    }
}

void SettingsMenu::apply_fps_counter_interval() {
    if (Node* const fps = fps_counter_node()) {
        fps->set("update_interval", fps_counter_interval_);
    }
}

void SettingsMenu::schedule_save() {
    if (save_timer_ == nullptr) {
        save_timer_ = memnew(Timer);
        save_timer_->set_one_shot(true);
        save_timer_->connect("timeout", callable_mp(this, &SettingsMenu::save_settings));
        add_child(save_timer_);
    }
    save_timer_->start(0.5);
}

double SettingsMenu::ui_scale() const {
    return global_scale();
}

double SettingsMenu::global_scale() const {
    Node* const ui = find(kUiScalePath);
    if (ui == nullptr) {
        return 2.0;
    }
    return static_cast<double>(ui->get("value"));
}

void SettingsMenu::set_global_scale(double value) {
    Node* const ui = find(kUiScalePath);
    if (ui != nullptr) {
        ui->call("set_scale", value);
    }
}

Node* SettingsMenu::find(const char* path) {
    SceneTree* const tree = Object::cast_to<SceneTree>(Engine::get_singleton()->get_main_loop());
    if (tree == nullptr || tree->get_root() == nullptr) {
        return nullptr;
    }
    return tree->get_root()->get_node_or_null(NodePath(path));
}

Node* SettingsMenu::player_controller() const {
    return find(kPlayerPath);
}

Node* SettingsMenu::chunk_manager() const {
    return find(kChunkManagerPath);
}

Node* SettingsMenu::crosshair_node() const {
    return find(kCrosshairPath);
}

Node* SettingsMenu::fps_counter_node() const {
    return find(kFpsCounterPath);
}

Node* SettingsMenu::block_outline_node() const {
    return find(kBlockOutlinePath);
}

Node* SettingsMenu::godrays_node() const {
    return find(kGodraysPath);
}

Node* SettingsMenu::cloud_layer_node() const {
    return find(kCloudLayerPath);
}

Node* SettingsMenu::shader_overlay_node() const {
    return find(kShaderOverlayPath);
}
