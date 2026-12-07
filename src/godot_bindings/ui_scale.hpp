#ifndef FARLANDS_GODOT_BINDINGS_UI_SCALE_HPP
#define FARLANDS_GODOT_BINDINGS_UI_SCALE_HPP

#include <godot_cpp/classes/node.hpp>

// Global GUI scale shared by every HUD surface, native. Replaces
// scripts/ui_scale.gd, which project.godot registers as the `UIScale` autoload.
//
// One unit is one logical pixel: at scale k a widget `n` units across is `n * k`
// screen pixels, so every surface stays on the same grid and the whole HUD grows
// together.
//
// The scale is an integer by construction -- a fractional scale resamples every
// texture and font -- so `set_scale` rounds and clamps rather than trusting the
// caller (the config file is the one writer that can hold a 2.5).
//
// Nothing about the call sites changed with the port: every HUD surface, the
// title screen and the wand reach this node as `/root/UIScale`, read `value` with
// Object::get and call `centered_origin` / `edge_origin` through Object::call, so
// the property and the two method names are the script's own.
class UIScale : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(UIScale, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // The scale the autoload starts at (the script's own `var value := 2.0`).
    static constexpr double kDefault = 2.0;
    // The clamp `set_scale` holds the scale inside.
    static constexpr double kMin = 1.0;
    static constexpr double kMax = 8.0;

    UIScale() = default;
    ~UIScale() override = default;

    static void _bind_methods();

    [[nodiscard]] double get_value() const { return value_; }

    // Use this rather than assigning `value`: it is the only place the rounding and
    // the clamp live, so the invariant cannot drift. It is also the property's
    // setter, so a GDScript `UIScale.value = 2.5` lands here too.
    void set_scale(double next);

    // The pixel offset that centers a `panel_units`-wide panel in a `viewport_px`
    // -wide viewport, snapped to whole units. Layout must go through this rather
    // than `(viewport - panel_px) / 2.0`: the naive form lands the panel (and every
    // slot inside it) on a half pixel whenever the viewport is an odd number of
    // pixels, which shows up as a one-pixel seam and resampled art.
    [[nodiscard]] double centered_origin(double viewport_px, double panel_units) const;

    // The same snap for a panel anchored to the far edge: `inset_units` in from it.
    // The hotbar uses inset 0 (its bottom edge sits on the screen's).
    [[nodiscard]] double edge_origin(double viewport_px, double panel_units, double inset_units) const;

private:
    // The scale, whole units 1..8.
    double value_ = kDefault;
};

#endif // FARLANDS_GODOT_BINDINGS_UI_SCALE_HPP
