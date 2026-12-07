// The general area of the settings page: the interface scale, the render
// distance, the FPS cap and the readout's repaint period, with the codec that
// exports and imports all four and the refresh that pulls them back in step.

#include "godot_bindings/settings_menu.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/settings_menu_internal.hpp"

#include "godot_bindings/chunk_manager.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <cmath>

using namespace godot;

namespace {

// A slider box's own HSlider, which `make_slider` stamps into the box's meta.
void set_slider_value(const Variant& box, double value) {
    Object* object = box;
    Control* control = Object::cast_to<Control>(object);
    if (control == nullptr) {
        return;
    }
    Object* slider_object = control->get_meta("slider");
    HSlider* slider = Object::cast_to<HSlider>(slider_object);
    if (slider != nullptr) {
        slider->set_value(value);
    }
}

}  // namespace

// The general area: the interface scale, the render distance, the FPS cap and the
// readout's repaint period.
Array SettingsMenu::build_general_sections() {
    const double u = ui_scale();
    // Status hint for import/export feedback, as the last row of the list.
    Label* hint = make_hint_label(u);

    Button* scale_btn = make_widget_button("", 180.0);
    row_value(scale_btn,
              String::num_int64(static_cast<int64_t>(std::llround(global_scale()))) + String("x"));
    scale_btn->connect("pressed",
                       callable_mp(this, &SettingsMenu::on_gui_scale_pressed).bind(as_variant(scale_btn)));

    VoxelEngine::ChunkManager* manager = Object::cast_to<VoxelEngine::ChunkManager>(chunk_manager());
    const double render_distance =
        manager != nullptr ? static_cast<double>(manager->get_render_distance())
                           : static_cast<double>(default_render_distance_);
    Control* rd =
        make_slider(render_distance, 2.0, 64.0, 1.0,
                    callable_mp(this, &SettingsMenu::on_render_distance_changed), String(" chunks"));
    Control* fps_cap = make_slider(
        static_cast<double>(fps_cap_), 0.0, 300.0, 1.0,
        callable_mp(this, &SettingsMenu::on_fps_cap_changed), String(" FPS"));
    // How often the readout repaints: short intervals show a burst of frames, long
    // ones average over it, and the counter counts frames itself so the number
    // matches the interval rather than the engine's rolling average.
    Control* counter = make_slider(
        fps_counter_interval_, 0.05, 2.0, 0.05,
        callable_mp(this, &SettingsMenu::on_fps_counter_interval_changed), String(" s"));

    Dictionary codec;
    codec["export"] = callable_mp(this, &SettingsMenu::export_general_code);
    codec["import"] = callable_mp(this, &SettingsMenu::import_general_code);
    codec["refresh"] =
        callable_mp(this, &SettingsMenu::refresh_general_rows)
            .bind(as_variant(scale_btn), as_variant(rd), as_variant(fps_cap));
    codec["hint"] = as_variant(hint);

    Array interface_rows;
    interface_rows.append(menu_row("GUI Scale", as_variant(scale_btn),
                                   callable_mp(this, &SettingsMenu::reset_gui_scale)
                                       .bind(as_variant(scale_btn))));

    Array performance_rows;
    performance_rows.append(menu_row(
        "Render Distance", as_variant(rd),
        callable_mp(this, &SettingsMenu::reset_render_distance).bind(as_variant(rd))));
    performance_rows.append(menu_row(
        "FPS Cap", as_variant(fps_cap),
        callable_mp(this, &SettingsMenu::reset_fps_cap).bind(as_variant(fps_cap))));
    performance_rows.append(menu_row(
        "FPS Counter Update Interval", as_variant(counter),
        callable_mp(this, &SettingsMenu::reset_fps_counter_interval)
            .bind(as_variant(counter))));

    Array interface_section;
    interface_section.append(String("Interface"));
    interface_section.append(interface_rows);

    Array performance_section;
    performance_section.append(String("Performance"));
    performance_section.append(performance_rows);

    Array codec_section;
    codec_section.append(String(""));
    Array empty_rows;
    codec_section.append(empty_rows);
    codec_section.append(codec);

    Array hint_section;
    hint_section.append(String(""));
    Array hint_rows;
    hint_rows.append(span_row(as_variant(hint)));
    hint_section.append(hint_rows);

    Array sections;
    sections.append(interface_section);
    sections.append(performance_section);
    sections.append(codec_section);
    sections.append(hint_section);
    return sections;
}

void SettingsMenu::on_gui_scale_pressed(Button* button) {
    static const double values[] = {1.0, 2.0, 3.0, 4.0};
    int32_t index = -1;
    for (int32_t i = 0; i < 4; ++i) {
        if (values[i] == std::round(global_scale())) {
            index = i;
        }
    }
    index = (index + 1) % 4;
    set_global_scale(values[index]);
    row_value(button, String::num_int64(static_cast<int64_t>(values[index])) + String("x"));
    schedule_save();
}

void SettingsMenu::reset_gui_scale(Button* button) {
    set_global_scale(default_gui_scale_);
    row_value(button,
              String::num_int64(static_cast<int64_t>(std::llround(default_gui_scale_))) + String("x"));
}

void SettingsMenu::on_render_distance_changed(double value) {
    VoxelEngine::ChunkManager* manager = Object::cast_to<VoxelEngine::ChunkManager>(chunk_manager());
    if (manager != nullptr) {
        manager->set_render_distance(static_cast<int32_t>(value));
    }
    schedule_save();
}

void SettingsMenu::reset_render_distance(Control* box) {
    set_slider_value(box, static_cast<double>(default_render_distance_));
    VoxelEngine::ChunkManager* manager = Object::cast_to<VoxelEngine::ChunkManager>(chunk_manager());
    if (manager != nullptr) {
        manager->set_render_distance(default_render_distance_);
    }
    schedule_save();
}

void SettingsMenu::on_fps_cap_changed(double value) {
    fps_cap_ = static_cast<int32_t>(value);
    Engine::get_singleton()->set_max_fps(fps_cap_);
    schedule_save();
}

void SettingsMenu::reset_fps_cap(Control* box) {
    set_slider_value(box, static_cast<double>(default_fps_cap_));
    fps_cap_ = default_fps_cap_;
    Engine::get_singleton()->set_max_fps(fps_cap_);
    schedule_save();
}

void SettingsMenu::on_fps_counter_interval_changed(double value) {
    fps_counter_interval_ = value;
    apply_fps_counter_interval();
    schedule_save();
}

void SettingsMenu::reset_fps_counter_interval(Control* box) {
    set_slider_value(box, default_fps_counter_interval_);
    fps_counter_interval_ = default_fps_counter_interval_;
    apply_fps_counter_interval();
    schedule_save();
}

void SettingsMenu::refresh_general_rows(Button* scale_button, Control* render_distance,
                                        Control* fps_cap) {
    row_value(scale_button,
              String::num_int64(static_cast<int64_t>(std::llround(global_scale()))) + String("x"));
    VoxelEngine::ChunkManager* manager = Object::cast_to<VoxelEngine::ChunkManager>(chunk_manager());
    if (manager != nullptr) {
        set_slider_value(render_distance, static_cast<double>(manager->get_render_distance()));
    }
    set_slider_value(fps_cap, static_cast<double>(fps_cap_));
}
