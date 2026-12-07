// The Sky page's rows: god rays, the sky's own colours, the cloud layer's
// colours and the two cloud knobs. Split from settings_menu_graphics.cpp, which
// owns the toggles and the dependency dimming every page shares.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/godrays_overlay.hpp"
#include "godot_bindings/settings_menu_internal.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/color_picker_button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>

using namespace godot;

namespace {

// A row of the two-column list: its label, the widget, and the callable that
// puts it back to its default.
Array make_row(const String& label, Control* control, const Callable& reset) {
    Array row;
    row.push_back(label);
    row.push_back(as_variant(control));
    row.push_back(reset);
    return row;
}

VoxelEngine::ChunkManager* world_of(Node* node) {
    return Object::cast_to<VoxelEngine::ChunkManager>(node);
}

GodRaysOverlay* godrays_of(Node* node) {
    return Object::cast_to<GodRaysOverlay>(node);
}

}  // namespace


Array SettingsMenu::build_sky_sections() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());

    ColorPickerButton* day_color = memnew(ColorPickerButton);
    if (world != nullptr) {
        day_color->set_pick_color(world->get_day_zenith_color());
    }
    style_button(day_color, kUnitOptionW);
    add_color_caption(day_color);
    day_color->connect("color_changed",
                       callable_mp(this, &SettingsMenu::on_sky_color).bind(String("day_zenith")));
    const Callable day_reset =
        callable_mp(this, &SettingsMenu::reset_sky_color).bind(String("day_zenith"));

    ColorPickerButton* night_color = memnew(ColorPickerButton);
    if (world != nullptr) {
        night_color->set_pick_color(world->get_night_zenith_color());
    }
    style_button(night_color, kUnitOptionW);
    add_color_caption(night_color);
    night_color->connect("color_changed",
                         callable_mp(this, &SettingsMenu::on_sky_color).bind(String("night_zenith")));
    const Callable night_reset =
        callable_mp(this, &SettingsMenu::reset_sky_color).bind(String("night_zenith"));

    ColorPickerButton* day_horizon = memnew(ColorPickerButton);
    if (world != nullptr) {
        day_horizon->set_pick_color(world->get_day_horizon_color());
    }
    style_button(day_horizon, kUnitOptionW);
    add_color_caption(day_horizon);
    // The tooltip on the Day Horizon picker lists the saved variants, so the hex
    // values stay with the control that uses them.
    int32_t variant_count = 0;
    const char* const* variants = settings_menu_detail::day_horizon_variants(&variant_count);
    String variant_text;
    for (int32_t i = 0; i < variant_count; ++i) {
        variant_text += String(variant_text.is_empty() ? "#" : "  #") + String(variants[i]);
    }
    day_horizon->set_tooltip_text(String("Saved day-horizon variants: ") + variant_text);
    day_horizon->connect("color_changed", callable_mp(this, &SettingsMenu::on_sky_color)
                                               .bind(String("day_horizon")));
    const Callable day_horizon_reset =
        callable_mp(this, &SettingsMenu::reset_sky_color).bind(String("day_horizon"));

    ColorPickerButton* night_horizon = memnew(ColorPickerButton);
    if (world != nullptr) {
        night_horizon->set_pick_color(world->get_night_horizon_color());
    }
    style_button(night_horizon, kUnitOptionW);
    add_color_caption(night_horizon);
    night_horizon->connect("color_changed", callable_mp(this, &SettingsMenu::on_sky_color)
                                                 .bind(String("night_horizon")));
    const Callable night_horizon_reset =
        callable_mp(this, &SettingsMenu::reset_sky_color).bind(String("night_horizon"));

    ColorPickerButton* day_cloud = memnew(ColorPickerButton);
    day_cloud->set_pick_color(cloud_day_color());
    style_button(day_cloud, kUnitOptionW);
    add_color_caption(day_cloud);
    day_cloud->connect("color_changed",
                       callable_mp(this, &SettingsMenu::on_sky_color).bind(String("day_cloud")));
    const Callable day_cloud_reset =
        callable_mp(this, &SettingsMenu::reset_sky_color).bind(String("day_cloud"));

    ColorPickerButton* night_cloud = memnew(ColorPickerButton);
    night_cloud->set_pick_color(cloud_night_color());
    style_button(night_cloud, kUnitOptionW);
    add_color_caption(night_cloud);
    night_cloud->connect("color_changed",
                         callable_mp(this, &SettingsMenu::on_sky_color).bind(String("night_cloud")));
    const Callable night_cloud_reset =
        callable_mp(this, &SettingsMenu::reset_sky_color).bind(String("night_cloud"));

    Control* cloud_layers_slider =
        make_slider(static_cast<double>(cloud_layers_value()), 0.0, 3.0, 1.0,
                    callable_mp(this, &SettingsMenu::on_sky_slider).bind(String("cloud_layers")));
    const Callable cloud_layers_reset =
        callable_mp(this, &SettingsMenu::reset_sky_slider).bind(String("cloud_layers"));

    Control* cloud_spacing_slider =
        make_slider(cloud_spacing_value(), 16.0, 512.0, 16.0,
                    callable_mp(this, &SettingsMenu::on_sky_slider).bind(String("cloud_spacing")),
                    String(" blocks"));
    const Callable cloud_spacing_reset =
        callable_mp(this, &SettingsMenu::reset_sky_slider).bind(String("cloud_spacing"));

    GodRaysOverlay* godrays = godrays_of(godrays_node());
    Button* godrays_btn = memnew(Button);
    const bool godrays_enabled = godrays != nullptr ? godrays->is_visible() : default_godrays_;
    row_value(godrays_btn, godrays_enabled ? "On" : "Off");
    style_button(godrays_btn, 180.0);
    godrays_btn->connect("pressed", callable_mp(this, &SettingsMenu::on_godrays_pressed));
    const Callable godrays_reset = callable_mp(this, &SettingsMenu::reset_godrays);

    Control* godrays_quality_slider = make_slider(
        static_cast<double>(godrays != nullptr ? godrays->get_quality() : default_godrays_quality_),
        25.0, 200.0, 25.0,
        callable_mp(this, &SettingsMenu::on_sky_slider).bind(String("godrays_quality")),
        String("%"));
    const Callable godrays_quality_reset =
        callable_mp(this, &SettingsMenu::reset_sky_slider).bind(String("godrays_quality"));

    sky_day_zenith_ = day_color;
    sky_night_zenith_ = night_color;
    sky_day_horizon_ = day_horizon;
    sky_night_horizon_ = night_horizon;
    sky_day_cloud_ = day_cloud;
    sky_night_cloud_ = night_cloud;
    sky_cloud_layers_ = cloud_layers_slider;
    sky_cloud_spacing_ = cloud_spacing_slider;
    sky_godrays_ = godrays_btn;
    sky_godrays_quality_ = godrays_quality_slider;

    Array rows;
    rows.push_back(make_row("God Rays", godrays_btn, godrays_reset));
    rows.push_back(make_row("God Ray Quality", godrays_quality_slider, godrays_quality_reset));
    rows.push_back(make_row("Day Sky Color", day_color, day_reset));
    rows.push_back(make_row("Day Horizon", day_horizon, day_horizon_reset));
    rows.push_back(make_row("Night Sky Color", night_color, night_reset));
    rows.push_back(make_row("Night Horizon", night_horizon, night_horizon_reset));
    rows.push_back(make_row("Day Cloud Colour", day_cloud, day_cloud_reset));
    rows.push_back(make_row("Night Cloud Colour", night_cloud, night_cloud_reset));
    rows.push_back(make_row("Cloud Layers", cloud_layers_slider, cloud_layers_reset));
    rows.push_back(make_row("Cloud Layer Spacing", cloud_spacing_slider, cloud_spacing_reset));

    Array section;
    section.push_back(String(""));
    section.push_back(rows);

    Array sections;
    sections.push_back(section);
    return sections;
}
