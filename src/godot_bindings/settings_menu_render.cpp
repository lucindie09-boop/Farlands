// The Lighting page: light and tone first, then how much of the far world is
// drawn and how finely. Ported from scripts/settings_menu.gd's
// `_build_lighting_sections` and the callbacks its rows closed over.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/settings_menu_internal.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/color_picker_button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>

using namespace godot;

namespace {

Array light_row(const String& label, Control* control, const Callable& reset) {
    Array row;
    row.push_back(label);
    row.push_back(as_variant(control));
    row.push_back(reset);
    return row;
}

HSlider* track_of(Control* box) {
    if (box == nullptr) {
        return nullptr;
    }
    const Variant slider = box->get_meta("slider", Variant());
    return Object::cast_to<HSlider>(slider);
}

void put_slider(Control* box, double value) {
    HSlider* slider = track_of(box);
    if (slider != nullptr) {
        slider->set_value(value);
    }
}

VoxelEngine::ChunkManager* world_of(Node* node) {
    return Object::cast_to<VoxelEngine::ChunkManager>(node);
}

}  // namespace

// --- Lighting row callbacks -------------------------------------------------

void SettingsMenu::on_lighting_color(const Color& color, const String& field) {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world == nullptr) {
        return;
    }
    if (field == "day_ground") {
        world->set_day_sky_color(color);
    } else if (field == "night_ground") {
        world->set_night_sky_color(color);
    } else if (field == "ao_color") {
        world->set_ao_color(color);
    } else if (field == "darkness") {
        world->set_darkness_color(color);
    }
    schedule_save();
}

void SettingsMenu::reset_lighting_color(const String& field) {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (field == "day_ground") {
        if (lit_day_ground_ != nullptr) {
            lit_day_ground_->set_pick_color(default_day_sky_);
        }
        if (world != nullptr) {
            world->set_day_sky_color(default_day_sky_);
        }
    } else if (field == "night_ground") {
        if (lit_night_ground_ != nullptr) {
            lit_night_ground_->set_pick_color(default_night_sky_);
        }
        if (world != nullptr) {
            world->set_night_sky_color(default_night_sky_);
        }
    } else if (field == "ao_color") {
        if (lit_ao_color_ != nullptr) {
            lit_ao_color_->set_pick_color(default_ao_color_);
        }
        if (world != nullptr) {
            world->set_ao_color(default_ao_color_);
        }
    } else if (field == "darkness") {
        if (lit_darkness_ != nullptr) {
            lit_darkness_->set_pick_color(default_darkness_color_);
        }
        if (world != nullptr) {
            world->set_darkness_color(default_darkness_color_);
        }
    }
    schedule_save();
}

void SettingsMenu::on_lighting_slider(double value, const String& field) {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world == nullptr) {
        return;
    }
    if (field == "ao_strength") {
        world->set_ao_strength(value);
    } else if (field == "contrast") {
        world->set_contrast(value);
    } else if (field == "saturation") {
        world->set_saturation(value);
    } else if (field == "lod_distance") {
        world->set_lod_distance(static_cast<int32_t>(value));
    } else if (field == "lod_detail") {
        world->set_lod_detail_level(static_cast<float>(value));
    } else if (field == "far_lod_distance") {
        world->set_far_lod_distance(static_cast<int32_t>(value));
    } else if (field == "far_lod_detail") {
        world->set_far_lod_detail_level(static_cast<float>(value));
    } else if (field == "far_spacing") {
        world->set_lod_grid_spacing(static_cast<int32_t>(value));
    } else if (field == "far_reach") {
        world->set_lod_grid_outer_rings(static_cast<int32_t>(value / kFarRingBlocks));
    }
    schedule_save();
}

void SettingsMenu::reset_lighting_slider(const String& field) {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (field == "ao_strength") {
        put_slider(lit_ao_strength_, default_ao_strength_);
        if (world != nullptr) {
            world->set_ao_strength(default_ao_strength_);
        }
    } else if (field == "contrast") {
        put_slider(lit_contrast_, default_contrast_);
        if (world != nullptr) {
            world->set_contrast(default_contrast_);
        }
    } else if (field == "saturation") {
        put_slider(lit_saturation_, default_saturation_);
        if (world != nullptr) {
            world->set_saturation(default_saturation_);
        }
    } else if (field == "lod_distance") {
        put_slider(lit_lod_dist_, static_cast<double>(default_lod_distance_));
        if (world != nullptr) {
            world->set_lod_distance(default_lod_distance_);
        }
    } else if (field == "lod_detail") {
        put_slider(lit_lod_detail_, default_lod_detail_);
        if (world != nullptr) {
            world->set_lod_detail_level(static_cast<float>(default_lod_detail_));
        }
    } else if (field == "far_lod_distance") {
        put_slider(lit_far_lod_dist_, static_cast<double>(default_far_lod_distance_));
        if (world != nullptr) {
            world->set_far_lod_distance(default_far_lod_distance_);
        }
    } else if (field == "far_lod_detail") {
        put_slider(lit_far_lod_detail_, default_far_lod_detail_);
        if (world != nullptr) {
            world->set_far_lod_detail_level(static_cast<float>(default_far_lod_detail_));
        }
    } else if (field == "far_spacing") {
        put_slider(lit_far_spacing_, static_cast<double>(default_lod_grid_spacing_));
        if (world != nullptr) {
            world->set_lod_grid_spacing(default_lod_grid_spacing_);
        }
    } else if (field == "far_reach") {
        put_slider(lit_far_reach_, static_cast<double>(default_lod_grid_outer_) * kFarRingBlocks);
        if (world != nullptr) {
            world->set_lod_grid_outer_rings(default_lod_grid_outer_);
        }
    }
    schedule_save();
}

// A spacing only builds when it DIVIDES a 256-block tile, so the row snaps the
// drag onto the values that work rather than displaying a number the geometry is
// not built at. Assigning the snapped value re-enters this handler once, with a
// value that is already snapped, so the correction settles after one pass.
void SettingsMenu::on_far_spacing_changed(double value) {
    const int32_t snapped = snap_lod_spacing(static_cast<int32_t>(value));
    if (static_cast<double>(snapped) != value) {
        put_slider(lit_far_spacing_, static_cast<double>(snapped));
    }
}

void SettingsMenu::on_smooth_lighting_pressed() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world == nullptr) {
        return;
    }
    world->set_smooth_lighting(!world->get_smooth_lighting());
    row_value(lit_smooth_, world->get_smooth_lighting() ? "On" : "Off");
    schedule_save();
}

void SettingsMenu::reset_smooth_lighting() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world != nullptr) {
        world->set_smooth_lighting(default_smooth_lighting_);
    }
    row_value(lit_smooth_, default_smooth_lighting_ ? "On" : "Off");
    schedule_save();
}

void SettingsMenu::on_far_mode_pressed() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world == nullptr) {
        return;
    }
    const bool next = !world->get_lod_grid_enabled();
    world->set_lod_grid_enabled(next);
    row_value(lit_far_mode_, next ? "Seed Grid" : "Off");
    schedule_save();
}

void SettingsMenu::reset_far_mode() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world != nullptr) {
        world->set_lod_grid_enabled(default_lod_grid_enabled_);
    }
    row_value(lit_far_mode_, default_lod_grid_enabled_ ? "Seed Grid" : "Off");
    schedule_save();
}

void SettingsMenu::refresh_lighting_rows() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (world == nullptr) {
        return;
    }
    if (lit_ao_color_ != nullptr) {
        lit_ao_color_->set_pick_color(world->get_ao_color());
    }
    put_slider(lit_ao_strength_, world->get_ao_strength());
    if (lit_darkness_ != nullptr) {
        lit_darkness_->set_pick_color(world->get_darkness_color());
    }
    put_slider(lit_contrast_, world->get_contrast());
    put_slider(lit_saturation_, world->get_saturation());
    row_value(lit_smooth_, world->get_smooth_lighting() ? "On" : "Off");
    // The LOD block travels in this code, so its rows are this refresh's business too.
    put_slider(lit_lod_dist_, static_cast<double>(world->get_lod_distance()));
    put_slider(lit_lod_detail_, world->get_lod_detail_level());
    put_slider(lit_far_lod_dist_, static_cast<double>(world->get_far_lod_distance()));
    put_slider(lit_far_lod_detail_, world->get_far_lod_detail_level());
    row_value(lit_far_mode_, world->get_lod_grid_enabled() ? "Seed Grid" : "Off");
    put_slider(lit_far_spacing_, static_cast<double>(world->get_lod_grid_spacing()));
    put_slider(lit_far_reach_,
               static_cast<double>(world->get_lod_grid_outer_rings()) * kFarRingBlocks);
    sync_sky_visuals();
}

// --- The Lighting page ------------------------------------------------------

Array SettingsMenu::build_lighting_sections() {
    const double u = ui_scale();
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    // Status hint for import/export feedback, as the last row of the list.
    Label* hint = make_hint_label(u);

    // These were the old Sky -> Day/Night Sky Color rows. They tint the ground's
    // sky light, not the zenith, so they belong with the other light controls.
    ColorPickerButton* day_ground = memnew(ColorPickerButton);
    style_button(day_ground, kUnitOptionW);
    add_color_caption(day_ground);
    if (world != nullptr) {
        day_ground->set_pick_color(world->get_day_sky_color());
    }
    day_ground->connect("color_changed",
                        callable_mp(this, &SettingsMenu::on_lighting_color).bind(String("day_ground")));
    const Callable day_ground_reset =
        callable_mp(this, &SettingsMenu::reset_lighting_color).bind(String("day_ground"));

    ColorPickerButton* night_ground = memnew(ColorPickerButton);
    style_button(night_ground, kUnitOptionW);
    add_color_caption(night_ground);
    if (world != nullptr) {
        night_ground->set_pick_color(world->get_night_sky_color());
    }
    night_ground->connect("color_changed", callable_mp(this, &SettingsMenu::on_lighting_color)
                                               .bind(String("night_ground")));
    const Callable night_ground_reset =
        callable_mp(this, &SettingsMenu::reset_lighting_color).bind(String("night_ground"));

    ColorPickerButton* ao_color = memnew(ColorPickerButton);
    style_button(ao_color, kUnitOptionW);
    add_color_caption(ao_color);
    if (world != nullptr) {
        ao_color->set_pick_color(world->get_ao_color());
    }
    ao_color->connect("color_changed",
                      callable_mp(this, &SettingsMenu::on_lighting_color).bind(String("ao_color")));
    const Callable ao_reset =
        callable_mp(this, &SettingsMenu::reset_lighting_color).bind(String("ao_color"));

    Control* ao_strength =
        make_slider(world != nullptr ? world->get_ao_strength() : 1.0, 0.0, 2.0, 0.05,
                    callable_mp(this, &SettingsMenu::on_lighting_slider).bind(String("ao_strength")));
    const Callable ao_strength_reset =
        callable_mp(this, &SettingsMenu::reset_lighting_slider).bind(String("ao_strength"));

    ColorPickerButton* dark_color = memnew(ColorPickerButton);
    style_button(dark_color, kUnitOptionW);
    add_color_caption(dark_color);
    if (world != nullptr) {
        dark_color->set_pick_color(world->get_darkness_color());
    }
    dark_color->connect("color_changed",
                        callable_mp(this, &SettingsMenu::on_lighting_color).bind(String("darkness")));
    const Callable dark_reset =
        callable_mp(this, &SettingsMenu::reset_lighting_color).bind(String("darkness"));

    Control* contrast =
        make_slider(world != nullptr ? world->get_contrast() : 1.0, 0.0, 2.0, 0.05,
                    callable_mp(this, &SettingsMenu::on_lighting_slider).bind(String("contrast")));
    const Callable contrast_reset =
        callable_mp(this, &SettingsMenu::reset_lighting_slider).bind(String("contrast"));

    Control* saturation =
        make_slider(world != nullptr ? world->get_saturation() : 1.0, 0.0, 2.0, 0.05,
                    callable_mp(this, &SettingsMenu::on_lighting_slider).bind(String("saturation")));
    const Callable saturation_reset =
        callable_mp(this, &SettingsMenu::reset_lighting_slider).bind(String("saturation"));

    Button* smooth_lighting = memnew(Button);
    const bool smooth_on = world != nullptr ? world->get_smooth_lighting() : false;
    row_value(smooth_lighting, smooth_on ? "On" : "Off");
    style_button(smooth_lighting, 180.0);
    // Smooth lighting only takes effect on the next world load.
    smooth_lighting->connect("pressed", callable_mp(this, &SettingsMenu::on_smooth_lighting_pressed));
    const Callable smooth_lighting_reset = callable_mp(this, &SettingsMenu::reset_smooth_lighting);

    // The level-of-detail ladder and the far field, moved here from Render: how
    // much of the world past the loaded chunks is drawn, and how finely.
    Control* lod_dist = make_slider(
        world != nullptr ? static_cast<double>(world->get_lod_distance()) : 0.0, 0.0, 64.0, 1.0,
        callable_mp(this, &SettingsMenu::on_lighting_slider).bind(String("lod_distance")),
        String(" chunks"));
    const Callable lod_reset =
        callable_mp(this, &SettingsMenu::reset_lighting_slider).bind(String("lod_distance"));

    Control* lod_detail = make_slider(
        world != nullptr ? world->get_lod_detail_level() : 0.5, 0.125, 1.0, 0.005,
        callable_mp(this, &SettingsMenu::on_lighting_slider).bind(String("lod_detail")));
    const Callable lod_detail_reset =
        callable_mp(this, &SettingsMenu::reset_lighting_slider).bind(String("lod_detail"));

    Control* far_lod_dist = make_slider(
        world != nullptr ? static_cast<double>(world->get_far_lod_distance()) : 16.0, 0.0, 64.0, 1.0,
        callable_mp(this, &SettingsMenu::on_lighting_slider).bind(String("far_lod_distance")),
        String(" chunks"));
    const Callable far_lod_reset =
        callable_mp(this, &SettingsMenu::reset_lighting_slider).bind(String("far_lod_distance"));

    Control* far_lod_detail = make_slider(
        world != nullptr ? world->get_far_lod_detail_level() : 0.25, 0.125, 1.0, 0.005,
        callable_mp(this, &SettingsMenu::on_lighting_slider).bind(String("far_lod_detail")));
    const Callable far_lod_detail_reset =
        callable_mp(this, &SettingsMenu::reset_lighting_slider).bind(String("far_lod_detail"));

    Button* far_mode_btn = make_widget_button(String(""), 180.0);
    row_value(far_mode_btn, world != nullptr && world->get_lod_grid_enabled() ? "Seed Grid" : "Off");
    far_mode_btn->connect("pressed", callable_mp(this, &SettingsMenu::on_far_mode_pressed));
    const Callable far_mode_reset = callable_mp(this, &SettingsMenu::reset_far_mode);

    Control* far_spacing = make_slider(
        world != nullptr ? static_cast<double>(world->get_lod_grid_spacing()) : 32.0, 8.0, 128.0, 8.0,
        callable_mp(this, &SettingsMenu::on_lighting_slider).bind(String("far_spacing")),
        String(" blocks"));
    // A spacing only builds when it divides a 256-block tile; the extra handler
    // snaps the drag onto the values that work.
    if (HSlider* far_spacing_track = track_of(far_spacing); far_spacing_track != nullptr) {
        far_spacing_track->connect("value_changed",
                                   callable_mp(this, &SettingsMenu::on_far_spacing_changed));
    }
    const Callable far_spacing_reset =
        callable_mp(this, &SettingsMenu::reset_lighting_slider).bind(String("far_spacing"));

    // How far the far field goes, as blocks PAST what the level ladder already
    // reaches: the extra distance is drawn at the outermost spacing.
    Control* far_reach = make_slider(
        world != nullptr ? static_cast<double>(world->get_lod_grid_outer_rings()) * kFarRingBlocks
                         : 0.0,
        0.0, 25600.0, 256.0,
        callable_mp(this, &SettingsMenu::on_lighting_slider).bind(String("far_reach")),
        String(" blocks"));
    const Callable far_reach_reset =
        callable_mp(this, &SettingsMenu::reset_lighting_slider).bind(String("far_reach"));

    lit_day_ground_ = day_ground;
    lit_night_ground_ = night_ground;
    lit_ao_color_ = ao_color;
    lit_darkness_ = dark_color;
    lit_ao_strength_ = ao_strength;
    lit_contrast_ = contrast;
    lit_saturation_ = saturation;
    lit_smooth_ = smooth_lighting;
    lit_lod_dist_ = lod_dist;
    lit_lod_detail_ = lod_detail;
    lit_far_lod_dist_ = far_lod_dist;
    lit_far_lod_detail_ = far_lod_detail;
    lit_far_mode_ = far_mode_btn;
    lit_far_spacing_ = far_spacing;
    lit_far_reach_ = far_reach;

    Dictionary codec;
    codec["export"] = callable_mp(this, &SettingsMenu::export_lighting_code);
    codec["import"] = callable_mp(this, &SettingsMenu::import_lighting_code);
    codec["refresh"] = callable_mp(this, &SettingsMenu::refresh_lighting_rows);
    codec["hint"] = as_variant(hint);

    Array light_rows;
    light_rows.push_back(light_row("Day Ground Light", day_ground, day_ground_reset));
    light_rows.push_back(light_row("Night Ground Light", night_ground, night_ground_reset));
    light_rows.push_back(light_row("AO Colour", ao_color, ao_reset));
    light_rows.push_back(light_row("AO Strength", ao_strength, ao_strength_reset));
    light_rows.push_back(light_row("Darkness Colour", dark_color, dark_reset));
    light_rows.push_back(light_row("Smooth Lighting", smooth_lighting, smooth_lighting_reset));

    Array image_rows;
    image_rows.push_back(light_row("Contrast", contrast, contrast_reset));
    image_rows.push_back(light_row("Saturation", saturation, saturation_reset));

    Array lod_rows;
    lod_rows.push_back(light_row("LOD Distance", lod_dist, lod_reset));
    lod_rows.push_back(light_row("LOD Detail Level", lod_detail, lod_detail_reset));
    lod_rows.push_back(light_row("Far LOD Distance", far_lod_dist, far_lod_reset));
    lod_rows.push_back(light_row("Far LOD Detail Level", far_lod_detail, far_lod_detail_reset));
    lod_rows.push_back(light_row("Far Mode", far_mode_btn, far_mode_reset));
    lod_rows.push_back(light_row("Far Grid Spacing", far_spacing, far_spacing_reset));
    lod_rows.push_back(light_row("Far Reach", far_reach, far_reach_reset));

    Array light_section;
    light_section.push_back(String("Light"));
    light_section.push_back(light_rows);

    Array image_section;
    image_section.push_back(String("Image"));
    image_section.push_back(image_rows);

    Array lod_section;
    lod_section.push_back(String("Level of Detail"));
    lod_section.push_back(lod_rows);

    // The section that carries the share code and the one that carries the hint:
    // an empty heading with nothing but the codec, and a span row.
    Array codec_section;
    codec_section.push_back(String(""));
    codec_section.push_back(Array());
    codec_section.push_back(codec);

    Array span;
    span.push_back(String(""));
    span.push_back(as_variant(hint));
    span.push_back(Variant());
    span.push_back(String("span"));
    Array span_rows;
    span_rows.push_back(span);
    Array hint_section;
    hint_section.push_back(String(""));
    hint_section.push_back(span_rows);

    Array sections;
    sections.push_back(light_section);
    sections.push_back(image_section);
    sections.push_back(lod_section);
    sections.push_back(codec_section);
    sections.push_back(hint_section);
    return sections;
}
