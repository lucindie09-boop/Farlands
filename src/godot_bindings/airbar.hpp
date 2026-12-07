#ifndef FARLANDS_GODOT_BINDINGS_AIRBAR_HPP
#define FARLANDS_GODOT_BINDINGS_AIRBAR_HPP

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/vector2.hpp>

// The breath row above the hotbar's right edge, native. Replaces the HUD breath script.
//
// Ten bubbles on the hearts' own grid -- a 9-texel sprite on an 8-unit pitch, so
// neighbours share an outline column and the two rows line up -- shown only while
// the breath is not full, i.e. the eye has gone under a liquid. Air is polled ten
// times a second in ticks; each bubble is one tenth of the maximum and a depleted
// slot reuses the same sprite under a dark modulate rather than a second file.
class Airbar : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(Airbar, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    static constexpr int32_t kBubbleCount = 10;
    static constexpr double kGapAboveHotbar = 2.0;
    static constexpr int32_t kBubbleTexels = 9;
    static constexpr int32_t kBubblePitchTexels = 8;
    static constexpr double kPollInterval = 0.1;

    Airbar();
    ~Airbar() override = default;

    static godot::Color empty_tint();

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    void _draw() override;

    // The frame body, bound for probes: a native `_process` is not callable by name.
    void step(double delta) { _process(delta); }

    // Where bubble `index` sits in the control, in units: the row right-aligned to
    // the hotbar's far edge, on the hearts' baseline.
    godot::Vector2 bubble_origin(int32_t index, double ui_scale) const;

    int32_t get_air() const { return air_; }
    void set_air(int32_t value) { air_ = value; }
    int32_t get_max_air() const { return max_air_; }
    void set_max_air(int32_t value) { max_air_ = value; }

private:
    double ui_scale_now() const;
    double centered_origin(double viewport_px, double panel_units) const;
    double edge_origin(double viewport_px, double panel_units, double inset_units) const;

    godot::Node* player_ = nullptr;
    godot::Ref<godot::Texture2D> bubble_texture_;
    godot::Ref<godot::Texture2D> hotbar_texture_;
    int32_t air_ = 0;
    int32_t max_air_ = 1;
    double poll_ = 0.0;
    godot::Vector2 last_size_;
    double last_ui_scale_ = -1.0;
};

#endif // FARLANDS_GODOT_BINDINGS_AIRBAR_HPP
