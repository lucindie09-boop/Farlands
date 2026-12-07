#ifndef FARLANDS_GODOT_BINDINGS_HURT_OVERLAY_HPP
#define FARLANDS_GODOT_BINDINGS_HURT_OVERLAY_HPP

#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/shader_material.hpp>

#include <cstdint>

// The screen's own reaction to being hurt, native. Replaces scripts/hurt_overlay.gd.
//
// The player already leans when a hit lands (engine-side, on the camera), so this is
// the other half of the same moment: a red edge that flashes with the hit and fades,
// and a heartbeat under it that stays while the health is low. Both read state the game
// already keeps — the `damaged` signal and the `health` property — so nothing here
// invents a second notion of hurt and the two cannot disagree with the health bar.
//
// The beat's shape is pure arithmetic in ui/hurt_beat.hpp; this node owns the signal,
// the clock and the two shader uniforms, and writes them only when they moved.
class HurtOverlay : public godot::ColorRect {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(HurtOverlay, godot::ColorRect)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    HurtOverlay() = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    // The frame body, bound for probes: a native `_process` is not callable by name.
    void step(double delta) { _process(delta); }
    // The player's `damaged` signal, bound so the connection can name it.
    void on_damaged(int32_t amount);

    // Probe surface: the two values the shader is handed, and the beat's phase.
    double get_flash() const { return flash_; }
    double get_pulse() const { return pulse_; }
    double get_beat_phase() const { return beat_phase_; }

private:
    int32_t health() const;
    void push();

    godot::Node* player_ = nullptr;
    godot::Ref<godot::ShaderMaterial> material_;
    double flash_ = 0.0;
    double pulse_ = 0.0;
    double beat_phase_ = 0.0;
    // What the shader was last given, so a still frame writes nothing.
    double push_flash_ = -1.0;
    double push_pulse_ = -1.0;
};

#endif // FARLANDS_GODOT_BINDINGS_HURT_OVERLAY_HPP
