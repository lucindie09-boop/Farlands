#ifndef FARLANDS_GODOT_BINDINGS_CROSSHAIR_HPP
#define FARLANDS_GODOT_BINDINGS_CROSSHAIR_HPP

#include "render/crosshair_shape.hpp"

#include <godot_cpp/classes/canvas_item.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/variant/color.hpp>

#include <cstdint>

class PlayerController;

// The native HUD crosshair (ported from scripts/crosshair.gd, now deleted).
//
// The public surface is the script's, and one part of it is a schema rather than an
// API: the sixteen property names are what scripts/settings_menu.gd harvests into
// `_crosshair_defaults` and writes to settings.cfg under `gui/<name>`. Renaming or
// retyping one silently drops every player's saved crosshair, which is what
// probes/probe_crosshair_props.gd exists to catch.
//
// Behaviour kept from the script, deliberately:
//  - the reticle is drawn in SCREEN pixels and is never scaled by UIScale, because
//    it marks where the aim ray lands and must stay the size it was configured at;
//  - the four menu flags are read every frame, so it hides and comes back on the
//    same frame as the compass, which reads the same four;
//  - the redraw is gated on a signature of the drawn state, so a still reticle
//    queues nothing.
//
// `draw_crosshair` is the script's own static and is still the single renderer for
// both call sites: this node's `_draw` and the settings menu's preview card
// (scripts/crosshair_preview.gd), which draws itself through it.
class Crosshair : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(Crosshair, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    Crosshair();
    ~Crosshair() override = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    void _draw() override;

    // The frame body, bound for probes: a native `_process` is not callable by name
    // from GDScript.
    void step(double delta) { _process(delta); }

    // The one renderer. Same arguments, same order, as the script's static, because
    // the preview card calls it positionally.
    static void draw_crosshair(godot::CanvasItem* canvas, int32_t centre_x, int32_t centre_y,
                               bool cross_on, int32_t width, int32_t segment, int32_t gap,
                               const godot::Color& cross_color, double cross_opacity, bool top_line,
                               bool dot_on, int32_t dot_size, const godot::Color& dot_color,
                               double dot_opacity, double cross_degrees, double dot_degrees,
                               bool dot_reference, bool marker_mode);

    bool get_cross_enabled() const { return cross_enabled_; }
    void set_cross_enabled(bool value) { cross_enabled_ = value; }
    double get_cross_length() const { return cross_length_; }
    void set_cross_length(double value) { cross_length_ = value; }
    double get_cross_thickness() const { return cross_thickness_; }
    void set_cross_thickness(double value) { cross_thickness_ = value; }
    double get_cross_spacing() const { return cross_spacing_; }
    void set_cross_spacing(double value) { cross_spacing_ = value; }
    double get_cross_opacity() const { return cross_opacity_; }
    void set_cross_opacity(double value) { cross_opacity_ = value; }
    godot::Color get_cross_color() const { return cross_color_; }
    void set_cross_color(const godot::Color& value) { cross_color_ = value; }
    bool get_top_line_enabled() const { return top_line_enabled_; }
    void set_top_line_enabled(bool value) { top_line_enabled_ = value; }
    double get_cross_rotation() const { return cross_rotation_; }
    void set_cross_rotation(double value) { cross_rotation_ = value; }
    bool get_cross_contrast() const { return cross_contrast_; }
    void set_cross_contrast(bool value) { cross_contrast_ = value; }
    bool get_dot_enabled() const { return dot_enabled_; }
    void set_dot_enabled(bool value) { dot_enabled_ = value; }
    double get_dot_size() const { return dot_size_; }
    void set_dot_size(double value) { dot_size_ = value; }
    double get_dot_opacity() const { return dot_opacity_; }
    void set_dot_opacity(double value) { dot_opacity_ = value; }
    godot::Color get_dot_color() const { return dot_color_; }
    void set_dot_color(const godot::Color& value) { dot_color_ = value; }
    double get_dot_rotation() const { return dot_rotation_; }
    void set_dot_rotation(double value) { dot_rotation_ = value; }
    bool get_dot_contrast() const { return dot_contrast_; }
    void set_dot_contrast(bool value) { dot_contrast_ = value; }
    bool get_cross_dot_collision() const { return cross_dot_collision_; }
    void set_cross_dot_collision(bool value) { cross_dot_collision_ = value; }

    // The player whose four menu flags hide the reticle. The scene leaves it alone
    // (the node finds /root/Main/Player itself, like the script did); probes set it.
    godot::Node* get_player_controller() const { return player_controller_; }
    void set_player_controller(godot::Node* node);

    // Probe surface: how many redraws the gate has asked for.
    int32_t get_redraw_count() const { return redraw_count_; }
    // The four flags that hide the reticle, read together: the gate hashes all four
    // and the draw asks whether any of them is up, so reading them separately would
    // be eight lookups a frame for one answer.
    struct MenuFlags {
        bool chat = false;
        bool inventory = false;
        bool settings = false;
        bool table_menu = false;

        [[nodiscard]] bool any() const {
            return chat || inventory || settings || table_menu;
        }
    };
    [[nodiscard]] MenuFlags read_menu_flags() const;

    // Probe surface: whether the reticle is currently suppressed by a menu.
    bool is_blocked() const;
    // Probe surface: the gate's own value, so a test can show it moves.
    int64_t get_signature() const;

private:
    void sync_material();
    // Takes the frame's flags rather than reading them again: `_process` has them.
    [[nodiscard]] int64_t compute_signature(const MenuFlags& flags) const;

    godot::Node* player_controller_ = nullptr;
    PlayerController* player_native_ = nullptr;

    godot::Ref<godot::ShaderMaterial> marker_material_;
    bool material_assigned_ = false;

    bool cross_enabled_ = true;
    double cross_length_ = 9.0;
    double cross_thickness_ = 2.0;
    double cross_spacing_ = 0.0;
    double cross_opacity_ = 1.0;
    godot::Color cross_color_ = godot::Color(1.0f, 1.0f, 1.0f, 1.0f);
    bool top_line_enabled_ = true;
    double cross_rotation_ = 0.0;
    bool cross_contrast_ = true;
    bool dot_enabled_ = false;
    double dot_size_ = 3.0;
    double dot_opacity_ = 1.0;
    godot::Color dot_color_ = godot::Color(1.0f, 1.0f, 1.0f, 1.0f);
    double dot_rotation_ = 0.0;
    bool dot_contrast_ = false;
    bool cross_dot_collision_ = true;

    int64_t last_signature_ = -1;
    int32_t redraw_count_ = 0;
    // The flags the last frame was drawn with. `_draw` uses them rather than reading
    // again, so the menu that hid the reticle is the one the draw skipped for; a node
    // with its processing off draws with the flags of its last frame.
    MenuFlags frame_flags_{};
};

#endif // FARLANDS_GODOT_BINDINGS_CROSSHAIR_HPP
