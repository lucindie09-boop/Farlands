// The native breath row: the hearts' grid on the hotbar's right edge, shown only
// while the eye is under a liquid.

#include "godot_bindings/airbar.hpp"

#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
// The ui scale is a whole number or a half of one; anything closer than a
// hundredth is the same scale, and comparing doubles for equality is not.
bool approx_equal(double a, double b) { return std::abs(a - b) < 0.01; }


// `UIScale` is still the GDScript autoload every HUD surface reads its grid from.
constexpr double kFallbackScale = 2.0;
// A depleted bubble is the same art dimmed, so nothing new has to be drawn or
// loaded for the empty state.
constexpr double kEmptyR = 0.28;
constexpr double kEmptyG = 0.30;
constexpr double kEmptyB = 0.36;

}  // namespace

Color Airbar::empty_tint() {
    return Color(kEmptyR, kEmptyG, kEmptyB, 1.0);
}

Airbar::Airbar() {
    ResourceLoader* loader = ResourceLoader::get_singleton();
    bubble_texture_ = loader->load("res://assets/textures/gui/bubble.png");
    hotbar_texture_ = loader->load("res://assets/textures/gui/hotbar.png");
}

void Airbar::_bind_methods() {
    ClassDB::bind_method(D_METHOD("step", "delta"), &Airbar::step);
    ClassDB::bind_method(D_METHOD("_bubble_origin", "index", "ui_scale"), &Airbar::bubble_origin);

    ClassDB::bind_method(D_METHOD("get_air"), &Airbar::get_air);
    ClassDB::bind_method(D_METHOD("set_air", "air"), &Airbar::set_air);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "air"), "set_air", "get_air");
    ClassDB::bind_method(D_METHOD("get_max_air"), &Airbar::get_max_air);
    ClassDB::bind_method(D_METHOD("set_max_air", "max_air"), &Airbar::set_max_air);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "max_air"), "set_max_air", "get_max_air");
}

void Airbar::_ready() {
    // Nearest, like every other GUI surface: the bubbles are pixel art drawn at a
    // whole-unit size, so linear filtering can only blur them.
    set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
}

double Airbar::ui_scale_now() const {
    Node* ui_scale = get_node_or_null("/root/UIScale");
    if (ui_scale == nullptr) {
        return kFallbackScale;
    }
    return static_cast<double>(ui_scale->get("value"));
}

double Airbar::centered_origin(double viewport_px, double panel_units) const {
    Node* ui_scale = get_node_or_null("/root/UIScale");
    if (ui_scale == nullptr) {
        return std::floor((std::floor(viewport_px / kFallbackScale) - panel_units) * 0.5) *
               kFallbackScale;
    }
    return static_cast<double>(ui_scale->call("centered_origin", viewport_px, panel_units));
}

double Airbar::edge_origin(double viewport_px, double panel_units, double inset_units) const {
    Node* ui_scale = get_node_or_null("/root/UIScale");
    if (ui_scale == nullptr) {
        return (std::floor(viewport_px / kFallbackScale) - panel_units - inset_units) *
               kFallbackScale;
    }
    return static_cast<double>(
        ui_scale->call("edge_origin", viewport_px, panel_units, inset_units));
}

void Airbar::_process(double delta) {
    if (player_ == nullptr) {
        player_ = get_node_or_null("/root/Main/Player");
    }
    poll_ += delta;
    if (poll_ < kPollInterval) {
        return;
    }
    poll_ = 0.0;
    int32_t new_air = 0;
    int32_t new_max = 1;
    if (player_ != nullptr) {
        if (player_->has_method("get_max_air")) {
            new_max = std::max<int32_t>(static_cast<int32_t>(
                                            static_cast<int64_t>(player_->call("get_max_air"))),
                                        1);
        }
        if (player_->has_method("get_air")) {
            new_air = std::clamp<int32_t>(
                static_cast<int32_t>(static_cast<int64_t>(player_->call("get_air"))), 0, new_max);
        }
    }
    const bool redraw = new_air != air_ || new_max != max_air_ || get_size() != last_size_ ||
                        !approx_equal(ui_scale_now(), last_ui_scale_);
    if (redraw) {
        air_ = new_air;
        max_air_ = new_max;
        last_size_ = get_size();
        last_ui_scale_ = ui_scale_now();
        queue_redraw();
    }
}

void Airbar::_draw() {
    // Full breath means not submerged: the row is absent, not empty.
    if (hotbar_texture_.is_null() || air_ >= max_air_) {
        return;
    }
    const double ui_scale = ui_scale_now();
    const double bubble_size = kBubbleTexels * ui_scale;
    const double per = static_cast<double>(max_air_) / static_cast<double>(kBubbleCount);
    for (int32_t i = 0; i < kBubbleCount; ++i) {
        // Slot i covers air ((i)*per, (i+1)*per]; it is full once the remaining air
        // still reaches its top, so the row empties from the right first.
        const bool full = static_cast<double>(air_) >= static_cast<double>(i + 1) * per;
        draw_texture_rect(bubble_texture_,
                          Rect2(bubble_origin(i, ui_scale), Vector2(bubble_size, bubble_size)),
                          false, full ? Color(1, 1, 1, 1) : empty_tint());
    }
}

Vector2 Airbar::bubble_origin(int32_t index, double ui_scale) const {
    if (hotbar_texture_.is_null()) {
        return Vector2();
    }
    const double hotbar_x = centered_origin(get_size().x, hotbar_texture_->get_width());
    const double hotbar_top = edge_origin(get_size().y, hotbar_texture_->get_height(), 0.0);
    const double row_units =
        kBubblePitchTexels * (kBubbleCount - 1) + static_cast<double>(kBubbleTexels);
    const double x = hotbar_x + (hotbar_texture_->get_width() - row_units) * ui_scale +
                     index * kBubblePitchTexels * ui_scale;
    const double y = hotbar_top - kGapAboveHotbar * ui_scale - kBubbleTexels * ui_scale;
    return Vector2(x, y);
}
