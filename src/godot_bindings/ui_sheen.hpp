#ifndef FARLANDS_GODOT_BINDINGS_UI_SHEEN_HPP
#define FARLANDS_GODOT_BINDINGS_UI_SHEEN_HPP

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/shader_material.hpp>

// One surface's travelling sheen, native. Replaces scripts/ui_sheen.gd.
//
// The node IS the surface: it draws one quad and its material paints the light,
// so a card's frame adds no branch to the title screen's own `_draw`. A node
// rather than a branch there because a material belongs to a CanvasItem, and
// because `visible` takes the whole draw away when the light is off instead of
// running a shader that outputs zero.
class UISheen : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(UISheen, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    UISheen();
    ~UISheen() override = default;

    static void _bind_methods();

    void _draw() override;

    // `amount` is how bright the light gets, `offset` where in its cycle this
    // surface starts, `ring` the frame width in pixels (0 for a whole face),
    // `rounded` the face's corner radius, and `units` the GUI scale in pixels,
    // because the bands are measured in interface units. Every caller passes all
    // five, so a surface can never keep a stale mode.
    void configure(double amount, double offset, double ring, double rounded, double units);
    void set_moving(bool on);
    bool is_moving() const { return moving_; }

private:
    void sync();

    godot::Ref<godot::ShaderMaterial> material_;
    bool moving_ = true;
    // `resized` fires before the material exists in a constructor-time resize,
    // so the handler is safe to call and does nothing until then.
    bool ready_ = false;
};

#endif  // FARLANDS_GODOT_BINDINGS_UI_SHEEN_HPP
