// The crosshair's bindings. The sixteen property names below are load-bearing: they
// are the keys scripts/settings_menu.gd harvests and saves under `gui/<name>`, so
// this list is the player's settings file, not just an API. probes/probe_crosshair_props.gd
// round-trips every one of them through the node to catch a rename or a retype.

#include "godot_bindings/crosshair.hpp"

#include <godot_cpp/core/class_db.hpp>

using namespace godot;

void Crosshair::_bind_methods() {
    ClassDB::bind_method(D_METHOD("step", "delta"), &Crosshair::step);
    ClassDB::bind_method(D_METHOD("set_player_controller", "node"), &Crosshair::set_player_controller);
    ClassDB::bind_method(D_METHOD("get_player_controller"), &Crosshair::get_player_controller);
    ClassDB::bind_method(D_METHOD("get_redraw_count"), &Crosshair::get_redraw_count);
    ClassDB::bind_method(D_METHOD("is_blocked"), &Crosshair::is_blocked);
    ClassDB::bind_method(D_METHOD("debug_signature"), &Crosshair::get_signature);

    // The preview card draws itself through the node's static, exactly as it called
    // the script's; the arguments are the same eighteen, in the same order.
    ClassDB::bind_static_method(
        "Crosshair",
        D_METHOD("draw_crosshair", "canvas", "centre_x", "centre_y", "cross_on", "width",
                 "segment", "gap", "cross_color", "cross_opacity", "top_line", "dot_on", "dot_size",
                 "dot_color", "dot_opacity", "cross_degrees", "dot_degrees", "dot_reference",
                 "marker_mode"),
        &Crosshair::draw_crosshair);

    ClassDB::bind_method(D_METHOD("set_cross_enabled", "value"), &Crosshair::set_cross_enabled);
    ClassDB::bind_method(D_METHOD("get_cross_enabled"), &Crosshair::get_cross_enabled);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cross_enabled"), "set_cross_enabled",
                 "get_cross_enabled");

    ClassDB::bind_method(D_METHOD("set_cross_length", "value"), &Crosshair::set_cross_length);
    ClassDB::bind_method(D_METHOD("get_cross_length"), &Crosshair::get_cross_length);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cross_length"), "set_cross_length",
                 "get_cross_length");

    ClassDB::bind_method(D_METHOD("set_cross_thickness", "value"), &Crosshair::set_cross_thickness);
    ClassDB::bind_method(D_METHOD("get_cross_thickness"), &Crosshair::get_cross_thickness);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cross_thickness"), "set_cross_thickness",
                 "get_cross_thickness");

    ClassDB::bind_method(D_METHOD("set_cross_spacing", "value"), &Crosshair::set_cross_spacing);
    ClassDB::bind_method(D_METHOD("get_cross_spacing"), &Crosshair::get_cross_spacing);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cross_spacing"), "set_cross_spacing",
                 "get_cross_spacing");

    ClassDB::bind_method(D_METHOD("set_cross_opacity", "value"), &Crosshair::set_cross_opacity);
    ClassDB::bind_method(D_METHOD("get_cross_opacity"), &Crosshair::get_cross_opacity);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cross_opacity"), "set_cross_opacity",
                 "get_cross_opacity");

    ClassDB::bind_method(D_METHOD("set_cross_color", "value"), &Crosshair::set_cross_color);
    ClassDB::bind_method(D_METHOD("get_cross_color"), &Crosshair::get_cross_color);
    ADD_PROPERTY(PropertyInfo(Variant::COLOR, "cross_color"), "set_cross_color", "get_cross_color");

    ClassDB::bind_method(D_METHOD("set_top_line_enabled", "value"),
                         &Crosshair::set_top_line_enabled);
    ClassDB::bind_method(D_METHOD("get_top_line_enabled"), &Crosshair::get_top_line_enabled);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "top_line_enabled"), "set_top_line_enabled",
                 "get_top_line_enabled");

    ClassDB::bind_method(D_METHOD("set_cross_rotation", "value"), &Crosshair::set_cross_rotation);
    ClassDB::bind_method(D_METHOD("get_cross_rotation"), &Crosshair::get_cross_rotation);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cross_rotation"), "set_cross_rotation",
                 "get_cross_rotation");

    ClassDB::bind_method(D_METHOD("set_cross_contrast", "value"), &Crosshair::set_cross_contrast);
    ClassDB::bind_method(D_METHOD("get_cross_contrast"), &Crosshair::get_cross_contrast);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cross_contrast"), "set_cross_contrast",
                 "get_cross_contrast");

    ClassDB::bind_method(D_METHOD("set_dot_enabled", "value"), &Crosshair::set_dot_enabled);
    ClassDB::bind_method(D_METHOD("get_dot_enabled"), &Crosshair::get_dot_enabled);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "dot_enabled"), "set_dot_enabled", "get_dot_enabled");

    ClassDB::bind_method(D_METHOD("set_dot_size", "value"), &Crosshair::set_dot_size);
    ClassDB::bind_method(D_METHOD("get_dot_size"), &Crosshair::get_dot_size);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dot_size"), "set_dot_size", "get_dot_size");

    ClassDB::bind_method(D_METHOD("set_dot_opacity", "value"), &Crosshair::set_dot_opacity);
    ClassDB::bind_method(D_METHOD("get_dot_opacity"), &Crosshair::get_dot_opacity);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dot_opacity"), "set_dot_opacity", "get_dot_opacity");

    ClassDB::bind_method(D_METHOD("set_dot_color", "value"), &Crosshair::set_dot_color);
    ClassDB::bind_method(D_METHOD("get_dot_color"), &Crosshair::get_dot_color);
    ADD_PROPERTY(PropertyInfo(Variant::COLOR, "dot_color"), "set_dot_color", "get_dot_color");

    ClassDB::bind_method(D_METHOD("set_dot_rotation", "value"), &Crosshair::set_dot_rotation);
    ClassDB::bind_method(D_METHOD("get_dot_rotation"), &Crosshair::get_dot_rotation);
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "dot_rotation"), "set_dot_rotation",
                 "get_dot_rotation");

    ClassDB::bind_method(D_METHOD("set_dot_contrast", "value"), &Crosshair::set_dot_contrast);
    ClassDB::bind_method(D_METHOD("get_dot_contrast"), &Crosshair::get_dot_contrast);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "dot_contrast"), "set_dot_contrast",
                 "get_dot_contrast");

    ClassDB::bind_method(D_METHOD("set_cross_dot_collision", "value"),
                         &Crosshair::set_cross_dot_collision);
    ClassDB::bind_method(D_METHOD("get_cross_dot_collision"), &Crosshair::get_cross_dot_collision);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "cross_dot_collision"), "set_cross_dot_collision",
                 "get_cross_dot_collision");
}
