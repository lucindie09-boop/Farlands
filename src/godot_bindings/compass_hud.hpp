#ifndef FARLANDS_GODOT_BINDINGS_COMPASS_HUD_HPP
#define FARLANDS_GODOT_BINDINGS_COMPASS_HUD_HPP

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/variant/string.hpp>

// The compass readout, native. Replaces the compass script.
//
// The cardinal direction the player's camera faces, drawn top-centre: one of eight
// letters at a 45-degree step, so the bearing is read ten times a second -- but the
// four menu flags are read every frame, because the crosshair reads the same four
// and the two readouts have to go and come back on the same frame.
class CompassHud : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(CompassHud, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // The readout in GUI units: 10 units of text, 1.5 units of outline, 7 units down
    // from the screen's top edge. Each is multiplied by the scale.
    static constexpr double kFontUnits = 10.0;
    static constexpr double kOutlineUnits = 1.5;
    static constexpr double kTopUnits = 7.0;
    static constexpr double kPollInterval = 0.1;

    CompassHud() = default;
    ~CompassHud() override = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    void _draw() override;

    // The frame body, bound for probes: a native `_process` is not callable by name.
    void step(double delta) { _process(delta); }

    // The bearing as a letter, from the camera's forward vector: 0 = north (-Z).
    godot::String bearing() const;
    // The four menus that hide the readout, asked of the player once per frame.
    bool menus_block() const;

    godot::String get_text() const { return text_; }

private:
    double ui_scale_now() const;

    godot::Node* player_ = nullptr;
    godot::String text_;
    double poll_ = 0.0;
    double last_ui_scale_ = -1.0;
    bool visible_state_ = false;
};

#endif // FARLANDS_GODOT_BINDINGS_COMPASS_HUD_HPP
