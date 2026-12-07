#ifndef FARLANDS_GODOT_BINDINGS_CROSSHAIR_PREVIEW_HPP
#define FARLANDS_GODOT_BINDINGS_CROSSHAIR_PREVIEW_HPP

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>

// The settings menu's reticle preview, native: the port of the GDScript card it replaced.
//
// It draws the live `HUD/Crosshair` node's state into a card, through the same
// `draw_crosshair` static that node draws itself with -- one renderer for both, so
// the card cannot drift from the reticle. The redraw is gated on a signature of the
// drawn state, so a still preview costs nothing.
class CrosshairPreview : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(CrosshairPreview, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    static constexpr const char* kSourcePath = "/root/Main/HUD/Crosshair";

    CrosshairPreview();
    ~CrosshairPreview() override = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    void _draw() override;

    // The frame body, bound for probes: a native `_process` is not callable by name.
    void step(double delta) { _process(delta); }

    // A hash of everything the card draws; a new value is a redraw. A collision can
    // only skip a redraw of a settings preview, which is why it is a hash at all.
    int64_t draw_signature() const;
    void sync_material();

    int64_t get_last_signature() const { return last_signature_; }
    godot::Ref<godot::ShaderMaterial> get_preview_material() const { return material_; }

private:
    godot::Node* source() const;

    godot::Ref<godot::Shader> contrast_shader_;
    godot::Ref<godot::ShaderMaterial> material_;
    int64_t last_signature_ = -1;
};

#endif // FARLANDS_GODOT_BINDINGS_CROSSHAIR_PREVIEW_HPP
