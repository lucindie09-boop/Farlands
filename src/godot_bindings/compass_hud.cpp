// The native compass readout. The letters are the same eight at the same 45-degree
// step as the script's; what is native is the per-frame menu gate and the redraw.

#include "godot_bindings/compass_hud.hpp"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/theme_db.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
// The ui scale is a whole number or a half of one; anything closer than a
// hundredth is the same scale, and comparing doubles for equality is not.
bool approx_equal(double a, double b) { return std::abs(a - b) < 0.01; }


constexpr double kFallbackScale = 2.0;

// The eight letters, north first: the index is the bearing over 45 degrees.
const char* const kDirections[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};

int32_t wrap_index(int32_t value, int32_t size) {
    const int32_t wrapped = value % size;
    return wrapped < 0 ? wrapped + size : wrapped;
}

}  // namespace

void CompassHud::_bind_methods() {
    ClassDB::bind_method(D_METHOD("step", "delta"), &CompassHud::step);
    ClassDB::bind_method(D_METHOD("bearing"), &CompassHud::bearing);
    ClassDB::bind_method(D_METHOD("menus_block"), &CompassHud::menus_block);
    ClassDB::bind_method(D_METHOD("get_text"), &CompassHud::get_text);
    ADD_PROPERTY(PropertyInfo(Variant::STRING, "_text"), "", "get_text");
}

void CompassHud::_ready() {
    set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
}

double CompassHud::ui_scale_now() const {
    Node* ui_scale = get_node_or_null("/root/UIScale");
    if (ui_scale == nullptr) {
        return kFallbackScale;
    }
    return static_cast<double>(ui_scale->get("value"));
}

bool CompassHud::menus_block() const {
    Node* player = get_node_or_null("/root/Main/Player");
    if (player == nullptr) {
        return false;
    }
    const char* const flags[4] = {"is_chat_open", "is_inventory_open", "is_settings_open",
                                  "is_table_menu_open"};
    for (const char* flag : flags) {
        if (player->has_method(flag) && static_cast<bool>(player->call(flag))) {
            return true;
        }
    }
    return false;
}

String CompassHud::bearing() const {
    Viewport* viewport = get_viewport();
    if (viewport == nullptr) {
        return String();
    }
    Camera3D* camera = viewport->get_camera_3d();
    if (camera == nullptr) {
        return String();
    }
    const Basis basis = camera->get_global_transform().basis;
    // 0 = north (-Z), 90 = east (+X).
    const Vector3 forward = -basis.get_column(2);
    const double yaw = Math::rad_to_deg(std::atan2(forward.x, -forward.z));
    const int32_t index = wrap_index(static_cast<int32_t>(std::round(yaw / 45.0)), 8);
    return String(kDirections[index]);
}

void CompassHud::_process(double delta) {
    const bool blocked = menus_block();
    String text = blocked ? String() : text_;
    if (!blocked) {
        poll_ += delta;
        // An empty readout is one that was hidden or never filled, so it is filled at
        // once: coming back on screen cannot show the last bearing for another tenth
        // of a second.
        if (poll_ >= kPollInterval || text_.is_empty()) {
            poll_ = 0.0;
            text = bearing();
        }
    }
    if (text != text_ || blocked != visible_state_ ||
        !approx_equal(ui_scale_now(), last_ui_scale_)) {
        text_ = text;
        visible_state_ = !blocked;
        last_ui_scale_ = ui_scale_now();
        queue_redraw();
    }
}

void CompassHud::_draw() {
    if (text_.is_empty()) {
        return;
    }
    const double scale = ui_scale_now();
    const Ref<Font> font = ThemeDB::get_singleton()->get_fallback_font();
    const int32_t font_size = static_cast<int32_t>(std::round(kFontUnits * scale));
    const Vector2 pos(get_size().x / 2.0, kTopUnits * scale);
    // Slight outline so it reads against both sky and ground.
    draw_string_outline(font, pos, text_, HORIZONTAL_ALIGNMENT_CENTER, -1, font_size,
                        std::max<int32_t>(1, static_cast<int32_t>(std::round(kOutlineUnits * scale))),
                        Color(0, 0, 0, 0.7));
    draw_string(font, pos, text_, HORIZONTAL_ALIGNMENT_CENTER, -1, font_size,
                Color(1, 1, 1, 0.85));
}
