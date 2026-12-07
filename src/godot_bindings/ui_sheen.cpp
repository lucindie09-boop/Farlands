// The travelling sheen: one quad, and the shader does the rest.

#include "godot_bindings/ui_sheen.hpp"

#include "godot_bindings/title_screen_internal.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/binder_common.hpp>

using namespace godot;

UISheen::UISheen() {
    // The sheen lies OVER rows the player is aiming at, so it must take neither
    // the click nor the pointer: a Control on top with the default filter would
    // swallow both, and the menu would stop responding wherever the light is.
    set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    // It draws its own quad, so it has no texture to be filtered; nearest keeps
    // the house rule's spirit but costs nothing here.
    set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
    material_.instantiate();
    material_->set_shader(title_ui::sheen_shader());
    set_material(material_);
    connect("resized", callable_mp(this, &UISheen::sync));
    set_visible(false);
    ready_ = true;
}

void UISheen::_bind_methods() {
    ClassDB::bind_method(D_METHOD("configure", "amount", "offset", "ring", "rounded", "units"),
                         &UISheen::configure);
    ClassDB::bind_method(D_METHOD("set_moving", "on"), &UISheen::set_moving);
    ClassDB::bind_method(D_METHOD("is_moving"), &UISheen::is_moving);
}

void UISheen::configure(double amount, double offset, double ring, double rounded, double units) {
    material_->set_shader_parameter("strength", amount);
    material_->set_shader_parameter("phase", offset);
    material_->set_shader_parameter("ring_width", ring);
    material_->set_shader_parameter("corner", rounded);
    material_->set_shader_parameter("unit", units);
    sync();
}

// Off is invisible, not black: an additive pass drawing zero is still a draw.
void UISheen::set_moving(bool on) {
    moving_ = on;
    sync();
}

void UISheen::sync() {
    if (!ready_ || material_.is_null()) {
        return;
    }
    const Vector2 size = get_size();
    material_->set_shader_parameter("size_px", size);
    set_visible(moving_ && size.x > 0.0 && size.y > 0.0);
}

void UISheen::_draw() {
    // White because the shader never reads COLOR: it writes the light it
    // computed. The rect is the whole node, which is what makes VERTEX in the
    // shader the node's own pixel coordinates.
    draw_rect(Rect2(Vector2(0, 0), get_size()), Color(1, 1, 1, 1));
}
