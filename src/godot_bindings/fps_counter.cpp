#include "godot_bindings/fps_counter.hpp"

#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

constexpr const char* kFontPath = "res://assets/fonts/munro.ttf";
// The label's font in GUI units: 15 units is the 30 px the scene used to pin, so the
// readout tracks the GUI scale like the rest of the HUD.
constexpr double kFontUnits = 15.0;
// A hand-edited zero in the settings file would otherwise repaint every frame; the
// menu's own slider stops at 0.05 s.
constexpr double kMinInterval = 0.01;

} // namespace

double FpsCounter::ui_scale() {
    if (ui_scale_node_ == nullptr) {
        ui_scale_node_ = get_node_or_null("/root/UIScale");
    }
    if (ui_scale_node_ == nullptr) {
        return 1.0;
    }
    return static_cast<double>(ui_scale_node_->get("value"));
}

void FpsCounter::apply_font_size(double scale) {
    last_ui_scale_ = scale;
    add_theme_font_size_override("font_size", static_cast<int32_t>(std::llround(kFontUnits * scale)));
}

void FpsCounter::_ready() {
    add_theme_font_override("font", ResourceLoader::get_singleton()->load(kFontPath));
    apply_font_size(ui_scale());
}

void FpsCounter::_process(double delta) {
    const double scale = ui_scale();
    if (std::abs(scale - last_ui_scale_) > 1e-6) {
        apply_font_size(scale);
    }
    timer_ += delta;
    ++frames_;
    if (timer_ >= std::max(update_interval_, kMinInterval)) {
        set_text(String("FPS: ") + String::num_int64(
                                     static_cast<int64_t>(std::llround(static_cast<double>(frames_) / timer_))));
        timer_ = 0.0;
        frames_ = 0;
    }
}

void FpsCounter::_bind_methods() {
    ClassDB::bind_method(D_METHOD("step", "delta"), &FpsCounter::step);
    ClassDB::bind_method(D_METHOD("get_timer"), &FpsCounter::get_timer);
    ClassDB::bind_method(D_METHOD("get_frames"), &FpsCounter::get_frames);
    ClassDB::bind_method(D_METHOD("set_update_interval", "value"), &FpsCounter::set_update_interval);
    ClassDB::bind_method(D_METHOD("get_update_interval"), &FpsCounter::get_update_interval);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "update_interval"), "set_update_interval",
                 "get_update_interval");
}
