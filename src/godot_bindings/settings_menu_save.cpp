// The settings menu's settings file: the one writer of settings.cfg, and the load
// that puts it back at startup. Split out of settings_menu.cpp to keep every file
// under the size gate; the table of rebindable actions is declared on the class.

#include "godot_bindings/settings_menu.hpp"

#include <godot_cpp/classes/config_file.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/viewport.hpp>

#include <algorithm>

using namespace godot;

void SettingsMenu::save_settings() {
    Ref<ConfigFile> cfg;
    cfg.instantiate();
    cfg->set_value("gui", "scale", global_scale());
    if (cfg->has_section_key("gui", "crosshair")) {
        cfg->erase_section_key("gui", "crosshair");
    }
    if (cfg->has_section_key("gui", "block_outline")) {
        cfg->erase_section_key("gui", "block_outline");
    }
    Node* const crosshair = crosshair_node();
    const Array crosshair_keys = crosshair_defaults_.keys();
    for (int32_t i = 0; i < crosshair_keys.size(); ++i) {
        const Variant key = crosshair_keys[i];
        cfg->set_value("gui", key,
                       crosshair != nullptr ? crosshair->get(key) : crosshair_defaults_[key]);
    }
    Node* const outline = block_outline_node();
    const Array outline_keys = block_outline_defaults_.keys();
    for (int32_t i = 0; i < outline_keys.size(); ++i) {
        const Variant key = outline_keys[i];
        cfg->set_value("gui", key, outline != nullptr ? outline->get(key)
                                                      : block_outline_defaults_[key]);
    }
    if (Node* const chunks = chunk_manager()) {
        cfg->set_value("lighting", "day_sky_color", chunks->call("get_day_sky_color"));
        cfg->set_value("lighting", "night_sky_color", chunks->call("get_night_sky_color"));
        cfg->set_value("lighting", "day_zenith_color", chunks->call("get_day_zenith_color"));
        cfg->set_value("lighting", "night_zenith_color", chunks->call("get_night_zenith_color"));
        cfg->set_value("lighting", "day_horizon_color", chunks->call("get_day_horizon_color"));
        cfg->set_value("lighting", "night_horizon_color", chunks->call("get_night_horizon_color"));
        cfg->set_value("lighting", "contrast", chunks->call("get_contrast"));
        cfg->set_value("lighting", "saturation", chunks->call("get_saturation"));
        cfg->set_value("lighting", "ao_color", chunks->call("get_ao_color"));
        cfg->set_value("lighting", "ao_strength", chunks->call("get_ao_strength"));
        cfg->set_value("lighting", "darkness_color", chunks->call("get_darkness_color"));
        cfg->set_value("lighting", "smooth_lighting", chunks->call("get_smooth_lighting"));
        cfg->set_value("render", "distance", chunks->call("get_render_distance"));
        cfg->set_value("render", "lod_distance", chunks->call("get_lod_distance"));
        cfg->set_value("render", "lod_detail_level", chunks->call("get_lod_detail_level"));
        cfg->set_value("render", "far_lod_distance", chunks->call("get_far_lod_distance"));
        cfg->set_value("render", "far_lod_detail_level", chunks->call("get_far_lod_detail_level"));
        cfg->set_value("render", "lod_grid_enabled", chunks->call("get_lod_grid_enabled"));
        cfg->set_value("render", "lod_grid_spacing", chunks->call("get_lod_grid_spacing"));
        cfg->set_value("render", "lod_grid_outer_rings", chunks->call("get_lod_grid_outer_rings"));
        cfg->set_value("render", "fog_mode", chunks->call("get_fog_mode"));
        cfg->set_value("render", "mipmaps_enabled", chunks->call("get_mipmaps_enabled"));
        cfg->set_value("render", "mipmap_bias", chunks->call("get_mipmap_bias"));
        cfg->set_value("render", "textures_enabled", chunks->call("get_textures_enabled"));
        cfg->set_value("render", "compression_enabled", chunks->call("get_compression_enabled"));
    }
    cfg->set_value("lighting", "day_cloud_color", cloud_day_color());
    cfg->set_value("lighting", "night_cloud_color", cloud_night_color());
    cfg->set_value("lighting", "cloud_layers", cloud_layers_value());
    cfg->set_value("lighting", "cloud_layer_spacing", cloud_spacing_value());
    if (Node* const godrays = godrays_node()) {
        cfg->set_value("render", "godrays", godrays->get("visible"));
        cfg->set_value("render", "godrays_quality", godrays->get("quality"));
    } else {
        cfg->set_value("render", "godrays", default_godrays_);
        cfg->set_value("render", "godrays_quality", default_godrays_quality_);
    }
    cfg->set_value("render", "fps_cap", fps_cap_);
    cfg->set_value("render", "fps_counter_interval", fps_counter_interval_);
    cfg->set_value("render", "msaa_3d", static_cast<int32_t>(get_viewport()->get_msaa_3d()));
    cfg->set_value("gui", "skin_dark_mode", skin_dark_mode_);
    cfg->set_value("gui", "skin_noise", skin_noise_);
    cfg->set_value("gui", "block_noise", block_noise_);
    // A shader's state is its switch plus one value per uniform, keyed by the
    // shader's id and the uniform's name. Screen Blur is the one entry a screen
    // borrows for its own backdrop, so the file records the player's state rather
    // than the panel's while one is up (see blur_chain.player_blur_state).
    Dictionary blur_state;
    if (Node* const overlay = shader_overlay_node()) {
        Node* const chain = overlay->get_node_or_null("BlurChain");
        if (chain != nullptr) {
            blur_state = chain->call("player_blur_state");
        }
        const Array definitions = overlay->call("get_definitions");
        for (int32_t i = 0; i < definitions.size(); ++i) {
            const Dictionary definition = definitions[i];
            const String id = definition.get("id", String());
            const Dictionary held = id == String(kPanelBlurId) ? blur_state : Dictionary();
            cfg->set_value("shaders", id + String("_enabled"),
                           held.get("enabled", overlay->call("is_enabled", id)));
            const Array params = definition.get("params", Array());
            for (int32_t p = 0; p < params.size(); ++p) {
                const Dictionary param = params[p];
                const String key = param.get("key", String());
                cfg->set_value("shaders", id + String("_") + key,
                               held.get(key, overlay->call("get_value", id, key)));
            }
        }
    }
    for (int32_t i = 0; i < control_binding_count(); ++i) {
        const String action = String(control_binding_action(i));
        cfg->set_value("controls", action, serialize_action_events(action));
    }
    cfg->save(kSettingsPath);
}

void SettingsMenu::load_settings() {
    if (!FileAccess::file_exists(kSettingsPath)) {
        return;
    }
    Ref<ConfigFile> cfg;
    cfg.instantiate();
    if (cfg->load(kSettingsPath) != OK) {
        return;
    }
    // The day's length used to be a setting here and nothing reads it now.
    if (cfg->has_section_key("lighting", "day_duration")) {
        cfg->erase_section_key("lighting", "day_duration");
        cfg->save(kSettingsPath);
    }
    set_global_scale(std::min(std::max(static_cast<double>(cfg->get_value("gui", "scale", global_scale())), 1.0), 4.0));
    Node* const crosshair = crosshair_node();
    if (crosshair != nullptr) {
        const Array keys = crosshair_defaults_.keys();
        for (int32_t i = 0; i < keys.size(); ++i) {
            const Variant key = keys[i];
            crosshair->set(key, cfg->get_value("gui", key, crosshair_defaults_[key]));
        }
    }
    Node* const outline = block_outline_node();
    if (outline != nullptr) {
        const Array keys = block_outline_defaults_.keys();
        for (int32_t i = 0; i < keys.size(); ++i) {
            const Variant key = keys[i];
            outline->set(key, cfg->get_value("gui", key, block_outline_defaults_[key]));
        }
    }
    if (Node* const chunks = chunk_manager()) {
        chunks->call("set_day_sky_color",
                     cfg->get_value("lighting", "day_sky_color", chunks->call("get_day_sky_color")));
        chunks->call("set_night_sky_color",
                     cfg->get_value("lighting", "night_sky_color", chunks->call("get_night_sky_color")));
        chunks->call("set_day_zenith_color",
                     cfg->get_value("lighting", "day_zenith_color", chunks->call("get_day_zenith_color")));
        chunks->call("set_night_zenith_color",
                     cfg->get_value("lighting", "night_zenith_color", chunks->call("get_night_zenith_color")));
        chunks->call("set_day_horizon_color",
                     cfg->get_value("lighting", "day_horizon_color", chunks->call("get_day_horizon_color")));
        chunks->call("set_night_horizon_color",
                     cfg->get_value("lighting", "night_horizon_color", chunks->call("get_night_horizon_color")));
        chunks->call("set_contrast", cfg->get_value("lighting", "contrast", chunks->call("get_contrast")));
        chunks->call("set_saturation", cfg->get_value("lighting", "saturation", chunks->call("get_saturation")));
        chunks->call("set_ao_color", cfg->get_value("lighting", "ao_color", chunks->call("get_ao_color")));
        chunks->call("set_ao_strength",
                     cfg->get_value("lighting", "ao_strength", chunks->call("get_ao_strength")));
        chunks->call("set_darkness_color",
                     cfg->get_value("lighting", "darkness_color", chunks->call("get_darkness_color")));
        chunks->call("set_smooth_lighting",
                     cfg->get_value("lighting", "smooth_lighting", chunks->call("get_smooth_lighting")));
        chunks->call("set_render_distance",
                     static_cast<int32_t>(cfg->get_value("render", "distance",
                                                         chunks->call("get_render_distance"))));
        chunks->call("set_lod_distance",
                     static_cast<int32_t>(cfg->get_value("render", "lod_distance",
                                                         chunks->call("get_lod_distance"))));
        chunks->call("set_lod_detail_level",
                     cfg->get_value("render", "lod_detail_level", chunks->call("get_lod_detail_level")));
        chunks->call("set_far_lod_distance",
                     static_cast<int32_t>(cfg->get_value("render", "far_lod_distance",
                                                         chunks->call("get_far_lod_distance"))));
        chunks->call("set_far_lod_detail_level",
                     cfg->get_value("render", "far_lod_detail_level",
                                    chunks->call("get_far_lod_detail_level")));
        chunks->call("set_lod_grid_spacing",
                     static_cast<int32_t>(cfg->get_value("render", "lod_grid_spacing",
                                                         chunks->call("get_lod_grid_spacing"))));
        chunks->call("set_lod_grid_outer_rings",
                     static_cast<int32_t>(cfg->get_value("render", "lod_grid_outer_rings",
                                                         chunks->call("get_lod_grid_outer_rings"))));
        // Enabled last, so the mode never comes up sampling a configuration the rest
        // of the load has not applied yet.
        chunks->call("set_lod_grid_enabled",
                     static_cast<bool>(cfg->get_value("render", "lod_grid_enabled",
                                                      chunks->call("get_lod_grid_enabled"))));
        chunks->call("set_fog_mode",
                     static_cast<int32_t>(cfg->get_value("render", "fog_mode", chunks->call("get_fog_mode"))));
        chunks->call("set_mipmaps_enabled",
                     cfg->get_value("render", "mipmaps_enabled", chunks->call("get_mipmaps_enabled")));
        chunks->call("set_mipmap_bias",
                     cfg->get_value("render", "mipmap_bias", chunks->call("get_mipmap_bias")));
        chunks->call("set_textures_enabled",
                     cfg->get_value("render", "textures_enabled", chunks->call("get_textures_enabled")));
        chunks->call("set_compression_enabled",
                     cfg->get_value("render", "compression_enabled", chunks->call("get_compression_enabled")));
    }
    if (Node* const godrays = godrays_node()) {
        godrays->set("visible",
                     static_cast<bool>(cfg->get_value("render", "godrays", default_godrays_)));
        const int32_t quality = static_cast<int32_t>(cfg->get_value(
            "render", "godrays_quality", default_godrays_quality_));
        godrays->set("quality", std::min(std::max(quality, 25), 200));
    }
    const int32_t loaded_fps_cap = static_cast<int32_t>(cfg->get_value("render", "fps_cap", default_fps_cap_));
    fps_cap_ = loaded_fps_cap != 60 ? loaded_fps_cap : default_fps_cap_;
    Engine::get_singleton()->set_max_fps(fps_cap_);
    fps_counter_interval_ = std::min(
        std::max(static_cast<double>(cfg->get_value("render", "fps_counter_interval",
                                                    default_fps_counter_interval_)),
                 0.05),
        2.0);
    apply_fps_counter_interval();
    get_viewport()->set_msaa_3d(static_cast<Viewport::MSAA>(
        static_cast<int32_t>(cfg->get_value("render", "msaa_3d", default_msaa_3d_))));
    skin_dark_mode_ = static_cast<bool>(cfg->get_value("gui", "skin_dark_mode", skin_dark_mode_));
    skin_noise_ = static_cast<double>(cfg->get_value("gui", "skin_noise", skin_noise_));
    block_noise_ = static_cast<double>(cfg->get_value("gui", "block_noise", block_noise_));
    if (Node* const overlay = shader_overlay_node()) {
        const Array definitions = overlay->call("get_definitions");
        for (int32_t i = 0; i < definitions.size(); ++i) {
            const Dictionary definition = definitions[i];
            const String id = definition.get("id", String());
            overlay->call("set_enabled", id,
                          static_cast<bool>(cfg->get_value("shaders", id + String("_enabled"),
                                                           definition.get("enabled", false))));
            const Array params = definition.get("params", Array());
            for (int32_t p = 0; p < params.size(); ++p) {
                const Dictionary param = params[p];
                const String key = param.get("key", String());
                const Variant fallback = param.get("default", 0.0);
                const Variant saved = cfg->get_value("shaders", id + String("_") + key, fallback);
                // Two statements rather than a ternary: the two arms are a bool and a
                // float, and a ternary whose arms do not share a type warns.
                if (String(param.get("type", "float")) == String("bool")) {
                    overlay->call("set_value", id, key, static_cast<bool>(saved));
                } else {
                    overlay->call("set_value", id, key, static_cast<double>(saved));
                }
            }
        }
    }
    for (int32_t i = 0; i < control_binding_count(); ++i) {
        const String action = String(control_binding_action(i));
        const Array saved = cfg->get_value("controls", action, Array());
        if (!saved.is_empty()) {
            apply_action_events(action, saved);
        }
    }
}

