#include "godot_bindings/ui_scale.hpp"

#include <godot_cpp/core/class_db.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

void UIScale::_bind_methods() {
    ClassDB::bind_method(D_METHOD("set_scale", "next"), &UIScale::set_scale);
    // Bound as a method as well as used as the property's getter: an ADD_PROPERTY
    // getter that is not in ClassDB reads as Nil.
    ClassDB::bind_method(D_METHOD("get_value"), &UIScale::get_value);
    ClassDB::bind_method(D_METHOD("centered_origin", "viewport_px", "panel_units"),
                         &UIScale::centered_origin);
    ClassDB::bind_method(D_METHOD("edge_origin", "viewport_px", "panel_units", "inset_units"),
                         &UIScale::edge_origin);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "value"), "set_scale", "get_value");
}

void UIScale::set_scale(double next) {
    // roundf then clampf, in the script's order: the scale is an integer, and the
    // clamp is what keeps a 2.5 out of the resampling every texture and font
    // would see.
    value_ = std::clamp(std::round(next), kMin, kMax);
}

double UIScale::centered_origin(double viewport_px, double panel_units) const {
    return std::floor((std::floor(viewport_px / value_) - panel_units) * 0.5) * value_;
}

double UIScale::edge_origin(double viewport_px, double panel_units, double inset_units) const {
    return (std::floor(viewport_px / value_) - panel_units - inset_units) * value_;
}
