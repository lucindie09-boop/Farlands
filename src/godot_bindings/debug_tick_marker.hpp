#ifndef FARLANDS_GODOT_BINDINGS_DEBUG_TICK_MARKER_HPP
#define FARLANDS_GODOT_BINDINGS_DEBUG_TICK_MARKER_HPP

#include <godot_cpp/classes/node.hpp>

#include <cstdint>

// One end of the physics tick's bracket (the F3 script's `TickClock` and `TickEnd`,
// which were two nodes for the same job). Two markers are put under the root while the debug
// screen is up: the start marker sits at the far negative end of the physics callback order and
// stamps the clock, the end marker at the far positive end and adds the difference. Everything
// that runs `_physics_process` in between -- every goblin, the player, the crowd, the engine's
// own dispatch -- is inside that difference, which is what the screen's "World tick" row is.
//
// Priority rather than tree order, because order is a property of who entered the tree first,
// which says nothing about a crowd spawned mid-session.
class DebugTickMarker : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(DebugTickMarker, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    DebugTickMarker() = default;

    static void _bind_methods();

    void _ready() override;
    void _physics_process(double delta) override;

    // Which end of the bracket this marker is, and (for the end) the marker it times against.
    void set_is_end(bool value) { is_end_ = value; }
    void set_clock(DebugTickMarker* clock) { clock_ = clock; }

    // Probe surface: the last completed window of ticks.
    [[nodiscard]] int64_t get_start_us() const { return start_us_; }
    [[nodiscard]] int64_t get_total_us() const { return total_us_; }
    [[nodiscard]] int64_t get_ticks() const { return ticks_; }
    void reset_totals() {
        total_us_ = 0;
        ticks_ = 0;
    }

private:
    bool is_end_ = false;
    DebugTickMarker* clock_ = nullptr;
    int64_t start_us_ = 0;
    int64_t total_us_ = 0;
    int64_t ticks_ = 0;
};

#endif // FARLANDS_GODOT_BINDINGS_DEBUG_TICK_MARKER_HPP
