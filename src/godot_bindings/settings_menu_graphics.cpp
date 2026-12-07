// The toggle widgets, the dependency dimming every page shares, and the Sky page.
// Everything here is one mechanical step from scripts/settings_menu.gd: a lambda
// in the script becomes a named callback bound with callable_mp, and the row
// pointers the script kept in closures are members of the class instead.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/cloud_layer.hpp"
#include "godot_bindings/godrays_overlay.hpp"
#include "godot_bindings/settings_menu_internal.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/color_picker_button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/spin_box.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/callable_method_pointer.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {

// A slider row is the box make_slider returns, with the HSlider itself under
// the "slider" meta: the box is what a row holds, the track is what a refresh
// and an editable flag address.
HSlider* slider_of(Control* box) {
    if (box == nullptr) {
        return nullptr;
    }
    const Variant slider = box->get_meta("slider", Variant());
    return Object::cast_to<HSlider>(slider);
}

void set_slider_value(Control* box, double value) {
    HSlider* slider = slider_of(box);
    if (slider != nullptr) {
        slider->set_value(value);
    }
}

VoxelEngine::ChunkManager* world_of(Node* node) {
    return Object::cast_to<VoxelEngine::ChunkManager>(node);
}

CloudLayer* clouds_of(Node* node) {
    return Object::cast_to<CloudLayer>(node);
}

GodRaysOverlay* godrays_of(Node* node) {
    return Object::cast_to<GodRaysOverlay>(node);
}

}  // namespace

// --- Toggles ----------------------------------------------------------------

Button* SettingsMenu::make_toggle(const String& field, bool value) {
    Button* button = memnew(Button);
    button->set_meta("option", field);
    button->set_text(value ? "On" : "Off");
    style_button(button, kUnitOptionW);
    crosshair_toggle_buttons_[field] = as_variant(button);
    button->connect("pressed", callable_mp(this, &SettingsMenu::on_crosshair_toggle).bind(field));
    return button;
}

Button* SettingsMenu::make_toggle_outline(const String& field, bool value) {
    Button* button = memnew(Button);
    button->set_meta("option", field);
    button->set_text(value ? "On" : "Off");
    style_button(button, kUnitOptionW);
    outline_toggle_buttons_[field] = as_variant(button);
    button->connect("pressed", callable_mp(this, &SettingsMenu::on_outline_toggle).bind(field));
    return button;
}

void SettingsMenu::on_crosshair_toggle(const String& field) {
    const bool next = !crosshair_val(field).booleanize();
    cross_set(field, next);
    row_value(Object::cast_to<Button>(crosshair_toggle_buttons_.get(field, Variant())), next ? "On" : "Off");
}

void SettingsMenu::on_outline_toggle(const String& field) {
    const bool next = !block_outline_val(field).booleanize();
    block_outline_set(field, next);
    row_value(Object::cast_to<Button>(outline_toggle_buttons_.get(field, Variant())), next ? "On" : "Off");
}

// --- Dependency dimming -----------------------------------------------------

// A row whose value can change nothing while another option is off reads dim.
// The rule is tagged on the widget rather than built into it, so the slider, the
// colour swatch and the toggle all dim the same way and none of them has to know
// what it is attached to.
Control* SettingsMenu::tag_needs(Control* control, const Array& needs) {
    control->set_meta("needs", needs);
    return control;
}

void SettingsMenu::repaint_needs(const Dictionary& controls, const Callable& read) {
    Array fields = controls.keys();
    for (int32_t i = 0; i < fields.size(); ++i) {
        Control* control = Object::cast_to<Control>(controls.get(fields[i], Variant()));
        if (control == nullptr || !control->has_meta("needs")) {
            continue;
        }
        Array needs = control->get_meta("needs", Variant());
        bool on = true;
        for (int32_t n = 0; n < needs.size(); ++n) {
            const Variant value = read.call(needs[n]);
            // A bool switch is on when true; a number (a strength, a count) is on
            // when it is not zero, which is how the script read both.
            const bool need_on = value.get_type() == Variant::BOOL
                                     ? value.booleanize()
                                     : !Math::is_zero_approx(static_cast<double>(value));
            on = on && need_on;
        }
        control->set_modulate(Color(1.0F, 1.0F, 1.0F, on ? 1.0F : static_cast<float>(kDependentAlpha)));
    }
}

// Paint the tags now and again on every press of the switch they name: from this
// page, a press is the only way one of these options can change.
void SettingsMenu::wire_needs(const Dictionary& controls, const Callable& read) {
    Dictionary wiring;
    wiring["controls"] = controls;
    wiring["read"] = read;
    // The page is rebuilt on every open, so the same area can wire twice; keep
    // one entry per wiring rather than growing the list on each rebuild.
    bool known = false;
    for (int32_t i = 0; i < wired_needs_.size(); ++i) {
        Dictionary entry = wired_needs_[i];
        if (static_cast<Dictionary>(entry["controls"]) == controls &&
            static_cast<Callable>(entry["read"]) == read) {
            known = true;
            break;
        }
    }
    if (!known) {
        wired_needs_.append(wiring);
    }
    repaint_needs(controls, read);
    const Callable repaint = callable_mp(this, &SettingsMenu::repaint_wired_needs);
    Array fields = controls.keys();
    for (int32_t i = 0; i < fields.size(); ++i) {
        Control* control = Object::cast_to<Control>(controls.get(fields[i], Variant()));
        if (control == nullptr || !control->has_meta("needs")) {
            continue;
        }
        Array needs = control->get_meta("needs", Variant());
        for (int32_t n = 0; n < needs.size(); ++n) {
            Button* toggle = Object::cast_to<Button>(controls.get(needs[n], Variant()));
            if (toggle != nullptr && !toggle->is_connected("pressed", repaint)) {
                toggle->connect("pressed", repaint);
            }
        }
    }
}

void SettingsMenu::repaint_wired_needs() {
    for (int32_t i = 0; i < wired_needs_.size(); ++i) {
        Dictionary entry = wired_needs_[i];
        const Callable read = entry["read"];
        if (read.is_valid()) {
            repaint_needs(entry["controls"], read);
        }
    }
}

void SettingsMenu::cross_refresh_controls(const Dictionary& controls) {
    Array fields = controls.keys();
    for (int32_t i = 0; i < fields.size(); ++i) {
        const String field = fields[i];
        const Variant value = crosshair_val(field);
        Control* control = Object::cast_to<Control>(controls.get(field, Variant()));
        if (control == nullptr) {
            continue;
        }
        // Button first, exactly as the script ordered it: a ColorPickerButton IS
        // a Button, so a colour row is a button row here too.
        if (Object::cast_to<Button>(control) != nullptr) {
            row_value(Object::cast_to<Button>(control), value.booleanize() ? "On" : "Off");
        } else if (Object::cast_to<SpinBox>(control) != nullptr) {
            Object::cast_to<SpinBox>(control)->set_value(static_cast<double>(value));
        } else if (control->has_meta("slider")) {
            set_slider_value(control, static_cast<double>(value));
        } else if (Object::cast_to<ColorPickerButton>(control) != nullptr) {
            Object::cast_to<ColorPickerButton>(control)->set_pick_color(value);
        }
    }
    repaint_needs(controls, callable_mp(this, &SettingsMenu::crosshair_val));
}

void SettingsMenu::block_outline_refresh_controls(const Dictionary& controls) {
    Array fields = controls.keys();
    for (int32_t i = 0; i < fields.size(); ++i) {
        const String field = fields[i];
        const Variant value = block_outline_val(field);
        Control* control = Object::cast_to<Control>(controls.get(field, Variant()));
        if (control == nullptr) {
            continue;
        }
        if (Object::cast_to<Button>(control) != nullptr) {
            row_value(Object::cast_to<Button>(control), value.booleanize() ? "On" : "Off");
        } else if (Object::cast_to<SpinBox>(control) != nullptr) {
            Object::cast_to<SpinBox>(control)->set_value(static_cast<double>(value));
        } else if (control->has_meta("slider")) {
            set_slider_value(control, static_cast<double>(value));
        } else if (Object::cast_to<ColorPickerButton>(control) != nullptr) {
            Object::cast_to<ColorPickerButton>(control)->set_pick_color(value);
        }
    }
    repaint_needs(controls, callable_mp(this, &SettingsMenu::block_outline_val));
}

// --- The cloud layer's knobs ------------------------------------------------

Color SettingsMenu::cloud_day_color() {
    CloudLayer* clouds = clouds_of(cloud_layer_node());
    return clouds != nullptr ? clouds->get_day_color() : default_day_cloud_;
}

Color SettingsMenu::cloud_night_color() {
    CloudLayer* clouds = clouds_of(cloud_layer_node());
    return clouds != nullptr ? clouds->get_night_color() : default_night_cloud_;
}

void SettingsMenu::set_cloud_day_color(const Color& color) {
    CloudLayer* clouds = clouds_of(cloud_layer_node());
    if (clouds != nullptr) {
        clouds->set_day_color(color);
    }
}

void SettingsMenu::set_cloud_night_color(const Color& color) {
    CloudLayer* clouds = clouds_of(cloud_layer_node());
    if (clouds != nullptr) {
        clouds->set_night_color(color);
    }
}

int32_t SettingsMenu::cloud_layers_value() {
    CloudLayer* clouds = clouds_of(cloud_layer_node());
    return clouds != nullptr ? clouds->get_cloud_layers() : default_cloud_layers_;
}

double SettingsMenu::cloud_spacing_value() {
    CloudLayer* clouds = clouds_of(cloud_layer_node());
    return clouds != nullptr ? clouds->get_cloud_layer_spacing() : default_cloud_spacing_;
}

void SettingsMenu::set_cloud_layers(int32_t value) {
    CloudLayer* clouds = clouds_of(cloud_layer_node());
    if (clouds != nullptr) {
        clouds->set_cloud_layers(value);
    }
}

void SettingsMenu::set_cloud_layer_spacing(double value) {
    CloudLayer* clouds = clouds_of(cloud_layer_node());
    if (clouds != nullptr) {
        clouds->set_cloud_layer_spacing(value);
    }
}

// --- Sky rows ---------------------------------------------------------------

void SettingsMenu::on_sky_color(const Color& color, const String& field) {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (field == "day_zenith") {
        if (world != nullptr) {
            world->set_day_zenith_color(color);
        }
    } else if (field == "night_zenith") {
        if (world != nullptr) {
            world->set_night_zenith_color(color);
        }
    } else if (field == "day_horizon") {
        if (world != nullptr) {
            world->set_day_horizon_color(color);
        }
    } else if (field == "night_horizon") {
        if (world != nullptr) {
            world->set_night_horizon_color(color);
        }
    } else if (field == "day_cloud") {
        set_cloud_day_color(color);
    } else if (field == "night_cloud") {
        set_cloud_night_color(color);
    }
    schedule_save();
}

void SettingsMenu::reset_sky_color(const String& field) {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    if (field == "day_zenith") {
        sky_day_zenith_->set_pick_color(default_day_zenith_);
        if (world != nullptr) {
            world->set_day_zenith_color(default_day_zenith_);
        }
    } else if (field == "night_zenith") {
        sky_night_zenith_->set_pick_color(default_night_zenith_);
        if (world != nullptr) {
            world->set_night_zenith_color(default_night_zenith_);
        }
    } else if (field == "day_horizon") {
        sky_day_horizon_->set_pick_color(default_day_horizon_);
        if (world != nullptr) {
            world->set_day_horizon_color(default_day_horizon_);
        }
    } else if (field == "night_horizon") {
        sky_night_horizon_->set_pick_color(default_night_horizon_);
        if (world != nullptr) {
            world->set_night_horizon_color(default_night_horizon_);
        }
    } else if (field == "day_cloud") {
        sky_day_cloud_->set_pick_color(default_day_cloud_);
        set_cloud_day_color(default_day_cloud_);
    } else if (field == "night_cloud") {
        sky_night_cloud_->set_pick_color(default_night_cloud_);
        set_cloud_night_color(default_night_cloud_);
    }
    schedule_save();
}

void SettingsMenu::on_sky_slider(double value, const String& field) {
    if (field == "cloud_layers") {
        set_cloud_layers(static_cast<int32_t>(value));
    } else if (field == "cloud_spacing") {
        set_cloud_layer_spacing(value);
    } else if (field == "godrays_quality") {
        GodRaysOverlay* godrays = godrays_of(godrays_node());
        if (godrays != nullptr) {
            godrays->set_quality(static_cast<int32_t>(value));
        }
    }
    schedule_save();
}

void SettingsMenu::reset_sky_slider(const String& field) {
    if (field == "cloud_layers") {
        set_slider_value(sky_cloud_layers_, static_cast<double>(default_cloud_layers_));
        set_cloud_layers(default_cloud_layers_);
    } else if (field == "cloud_spacing") {
        set_slider_value(sky_cloud_spacing_, default_cloud_spacing_);
        set_cloud_layer_spacing(default_cloud_spacing_);
    } else if (field == "godrays_quality") {
        set_slider_value(sky_godrays_quality_, static_cast<double>(default_godrays_quality_));
        GodRaysOverlay* godrays = godrays_of(godrays_node());
        if (godrays != nullptr) {
            godrays->set_quality(default_godrays_quality_);
        }
    }
    schedule_save();
}

void SettingsMenu::on_godrays_pressed() {
    GodRaysOverlay* godrays = godrays_of(godrays_node());
    const bool next = !(godrays != nullptr ? godrays->is_visible() : default_godrays_);
    if (godrays != nullptr) {
        godrays->set_visible(next);
    }
    row_value(sky_godrays_, next ? "On" : "Off");
    schedule_save();
}

void SettingsMenu::reset_godrays() {
    GodRaysOverlay* godrays = godrays_of(godrays_node());
    if (godrays != nullptr) {
        godrays->set_visible(default_godrays_);
    }
    row_value(sky_godrays_, default_godrays_ ? "On" : "Off");
    schedule_save();
}

// The rows re-read the world, so an imported FAR code (which writes the sky out
// of band) leaves every one of them showing what the world actually holds.
void SettingsMenu::refresh_sky_rows() {
    VoxelEngine::ChunkManager* world = world_of(chunk_manager());
    GodRaysOverlay* godrays = godrays_of(godrays_node());
    if (world != nullptr) {
        if (sky_day_zenith_ != nullptr) {
            sky_day_zenith_->set_pick_color(world->get_day_zenith_color());
        }
        if (sky_night_zenith_ != nullptr) {
            sky_night_zenith_->set_pick_color(world->get_night_zenith_color());
        }
        if (sky_day_horizon_ != nullptr) {
            sky_day_horizon_->set_pick_color(world->get_day_horizon_color());
        }
        if (sky_night_horizon_ != nullptr) {
            sky_night_horizon_->set_pick_color(world->get_night_horizon_color());
        }
    }
    if (sky_day_cloud_ != nullptr) {
        sky_day_cloud_->set_pick_color(cloud_day_color());
    }
    if (sky_night_cloud_ != nullptr) {
        sky_night_cloud_->set_pick_color(cloud_night_color());
    }
    set_slider_value(sky_cloud_layers_, static_cast<double>(cloud_layers_value()));
    set_slider_value(sky_cloud_spacing_, cloud_spacing_value());
    if (sky_godrays_ != nullptr) {
        const bool on = godrays != nullptr ? godrays->is_visible() : default_godrays_;
        row_value(sky_godrays_, on ? "On" : "Off");
    }
    set_slider_value(sky_godrays_quality_,
                     static_cast<double>(godrays != nullptr ? godrays->get_quality()
                                                            : default_godrays_quality_));
}

void SettingsMenu::sync_sky_visuals() {
    for (int32_t i = 0; i < sky_visual_syncs_.size(); ++i) {
        Callable sync = sky_visual_syncs_[i];
        if (sync.is_valid()) {
            sync.call();
        }
    }
    refresh_sky_rows();
}

