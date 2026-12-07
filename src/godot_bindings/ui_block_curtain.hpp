#ifndef FARLANDS_GODOT_BINDINGS_UI_BLOCK_CURTAIN_HPP
#define FARLANDS_GODOT_BINDINGS_UI_BLOCK_CURTAIN_HPP

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/physics_material.hpp>
#include <godot_cpp/classes/rectangle_shape2d.hpp>
#include <godot_cpp/classes/rigid_body2d.hpp>
#include <godot_cpp/classes/static_body2d.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <cstdint>
#include <unordered_map>
#include <vector>

// The screen-change cover, native. Replaces scripts/ui_block_curtain.gd.
//
// A sheet of black blocks falls on the screen, collides, piles up, settles and is then
// dropped away. The motion is the engine's own 2D physics — every block is a
// `RigidBody2D` with its own mass, spin and friction, the screen's bottom and sides are
// static bodies, and the pile is whatever those laws produce. "Settled" is therefore a
// measurement (the pile's top edge has stopped climbing and enough of the sheet is in),
// not a schedule; the fall's order is the fall's answer.
//
// The script this replaces was a node built at run time, so the node is still built at
// run time: `play_cover()` raises the sheet and sets the transition's own physics rate,
// `covered` fires once the wall is closed, and `play_reveal()` drops the lattice that
// takes over from the pile. Everything the menu awaits is unchanged
// (`scripts/menu_layer.gd` calls `play_cover`, `play_reveal`, `skip` and awaits both
// signals).
//
// Three details are physics rather than decoration, and each is explained where it is
// used: the transition runs at 300 Hz, the collider is smaller than the drawn square, and
// a block freezes into the pile only once it has come to rest on something solid.
class UIBlockCurtain : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(UIBlockCurtain, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // One square of the lattice the wall becomes once the pile has landed. Both the drop
    // and the skip's blast are drawn, not simulated: the fall was the effect, and what is
    // left has to tile the screen exactly.
    struct Cell {
        double x = 0.0;
        double y = 0.0;
        double size = 0.0;
        double delay = 0.0;
        double drift = 0.0;
        double vy = 0.0;
        godot::Vector2 vel;
        godot::Vector2 offset;
        double angle = 0.0;
        double spin = 0.0;
    };

    UIBlockCurtain() = default;
    ~UIBlockCurtain() override = default;

    static void _bind_methods();

    void _ready() override;
    void _exit_tree() override;
    void _process(double delta) override;
    void _physics_process(double delta) override;
    void _draw() override;
    void _unhandled_input(const godot::Ref<godot::InputEvent>& event) override;

    // Start covering the screen. `reduce_motion` swaps the pile for a short fade (the
    // form the removed Reduce Motion setting selected).
    void play_cover(bool reduce_motion = false);
    // Ask to uncover. Honoured once the pile has settled and held.
    void play_reveal();
    // Jump to the end of the running part, throwing the wall away from `from` in viewport
    // coordinates; the screen centre when the press had no position. Idempotent, safe
    // while idle.
    void skip(const godot::Vector2& from);
    bool is_active() const { return phase_ != kPhaseIdle; }

    // Probe surface: the phase, the swell's current scale, whether the wall is sealed,
    // how many cells the lattice holds, and the frame bodies (a native `_process` and
    // `_physics_process` are not callable by name).
    void step(double delta) { _process(delta); }
    void step_physics(double delta) { _physics_process(delta); }
    void handle_input(const godot::Ref<godot::InputEvent>& event) { _unhandled_input(event); }
    int32_t get_phase() const { return phase_; }
    double get_draw_scale() const { return draw_scale_; }
    bool is_sealed() const { return sealed_; }
    // The square's side, which is also the collider's: the pile's own scale.
    double get_side() const { return side_; }
    int32_t get_cell_count() const { return static_cast<int32_t>(cells_.size()); }
    int32_t get_body_count() const { return static_cast<int32_t>(bodies_.size()); }
    bool is_grid_up() const { return grid_up_; }
    // The lattice and the falling bodies as plain dictionaries. A native node hands out
    // neither, and the pile's own numbers (where each block went, how far it turned) are
    // what the probe's collision and blast checks are made of.
    godot::Array cell_states() const;
    godot::Array body_states() const;

    // The two measurements the swell is decided by, bound so a probe can ask a placed
    // wall the question the eye asks.
    double coverage(int32_t columns, int32_t rows);
    godot::Dictionary scanline_coverage(double step, double slack);

    static constexpr int kGridCols = 12;
    static constexpr int kPhaseIdle = 0;
    static constexpr int kPhaseCover = 1;
    static constexpr int kPhaseHold = 2;
    static constexpr int kPhaseCovered = 4;
    static constexpr int kPhaseReveal = 5;

private:
    // The screen is the authority on the curtain's size: the parent is a CanvasLayer,
    // which is not a Control, so there is no parent rect to anchor against.
    void fit();
    void set_physics_rate(int32_t ticks);
    void restore_physics_rate();

    void build_world();
    void add_wall(const godot::Vector2& centre, const godot::Vector2& extents, bool is_floor);
    void add_body(const godot::Vector2& at);
    void clear_world();
    void freeze_bodies();
    [[nodiscard]] bool has_support(const godot::RigidBody2D* body) const;
    [[nodiscard]] double overlap_with(const godot::RigidBody2D* body) const;

    void process_fade(double delta);
    void process_cover(double delta);
    void process_hold(double delta);
    void show_grid();
    void process_reveal(double delta);
    [[nodiscard]] bool cell_on_screen(const Cell& cell) const;
    void begin_reveal();
    void begin_blast();
    void finish_reveal();
    void enter_hold();
    void emit_covered();

    void draw_cells();

    std::vector<godot::RigidBody2D*> bodies_;
    // Where each body was when its stillness window opened, and how long it has run. The
    // engine's own sleep is island-wide, so one rocking block keeps a dense pile awake;
    // displacement over time is what "landed" means here.
    std::unordered_map<godot::RigidBody2D*, godot::Vector3> still_anchor_;
    std::unordered_map<godot::RigidBody2D*, double> still_time_;
    std::vector<godot::StaticBody2D*> walls_;
    std::vector<Cell> cells_;
    godot::Ref<godot::PhysicsMaterial> material_;
    godot::StaticBody2D* floor_ = nullptr;

    double draw_scale_ = 0.92;
    bool sealed_ = false;
    double seal_timer_ = 0.0;
    // When the wall closed, on the hold's own clock; negative while it is still swelling.
    double sealed_at_ = -1.0;
    bool grid_up_ = false;
    // Highest block (smallest y) and how long that height has held.
    double top_y_ = 0.0;
    double top_settled_ = 0.0;
    int32_t phase_ = kPhaseIdle;
    double side_ = 0.0;
    double elapsed_ = 0.0;
    // Wall clock for the fuses: `elapsed_` only advances while the frame loop runs, which
    // is exactly what a stalled transition stops.
    uint64_t started_ms_ = 0;
    uint64_t hold_ms_ = 0;
    double hold_ = 0.0;
    double backing_ = 0.0;
    bool reduce_motion_ = false;
    bool has_emitted_ = false;
    bool reveal_requested_ = false;
    // Where the skip was pressed, and whether this reveal is that blast. A point at
    // infinity is "no press": the normal reveal drops the lattice instead.
    godot::Vector2 blast_from_;
    bool blast_ = false;
    int32_t saved_ticks_ = 0;
    int32_t saved_steps_ = 0;
};

#endif // FARLANDS_GODOT_BINDINGS_UI_BLOCK_CURTAIN_HPP
