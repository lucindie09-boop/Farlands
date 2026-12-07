#ifndef FARLANDS_GODOT_BINDINGS_FPS_COUNTER_HPP
#define FARLANDS_GODOT_BINDINGS_FPS_COUNTER_HPP

#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/node.hpp>

#include <cstdint>

// The FPS readout, native. Replaces scripts/fps_counter.gd.
//
// The count is the node's own: frames drawn since the last repaint over the seconds
// since the last repaint. The engine's own `Performance.TIME_FPS` is a rolling average
// of about a second, so at an interval shorter than that it would repeat a stale number
// and at a longer one it would report the last second rather than the interval that was
// asked for.
//
// `update_interval` is the settings menu's row (it reads the value as the row's default
// and writes it back), so the property keeps the script's name; the label's font is
// sized in GUI units so the readout grows with the rest of the HUD.
class FpsCounter : public godot::Label {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(FpsCounter, godot::Label)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    FpsCounter() = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    // The frame body, bound for probes: a native `_process` is not callable by name.
    void step(double delta) { _process(delta); }

    double get_update_interval() const { return update_interval_; }
    void set_update_interval(double value) { update_interval_ = value; }
    // Probe surface: the window the last reading averaged, and its frame count.
    double get_timer() const { return timer_; }
    int32_t get_frames() const { return frames_; }

private:
    // The HUD's shared scale, read from the `UIScale` autoload.
    double ui_scale();
    void apply_font_size(double scale);

    double update_interval_ = 0.25;
    double timer_ = 0.0;
    int32_t frames_ = 0;
    double last_ui_scale_ = -1.0;
    godot::Node* ui_scale_node_ = nullptr;
};

#endif // FARLANDS_GODOT_BINDINGS_FPS_COUNTER_HPP
