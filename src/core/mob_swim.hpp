#ifndef FARLANDS_MOB_SWIM_HPP
#define FARLANDS_MOB_SWIM_HPP

// -----------------------------------------------------------------------------
// A body in water: the stroke, the heading, and the float when there is nothing to steer at.
//
// Ported from `Goblin::_swim()` (src/godot_bindings/goblin_move.cpp:76-121): in water the jump
// control is the stroke, so a swimmer presses it every tick; a route or a target still gives
// the heading; and with neither, the body floats and paddles at the nearest dry column it can
// find, or holds where it is. The walking clocks are reset in water because a swimmer is never
// on the ground.
//
// What is not ported: the shore search itself, which needs the world. This decides; the caller
// supplies `aim` from its own scan (V1 reuses the route, and floats when it has none).
//
// Engine-free and header-only: three flags and one answer.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstdint>

namespace VoxelEngine {
namespace mob_swim {

// The game's own shore numbers (goblin_config.hpp:142-143). A caller that scans for a shore
// rescans on this clock and inside this reach.
inline constexpr int32_t kShoreReach = 12;
inline constexpr int32_t kShoreRescanTicks = 20;

// What the body knows on this tick.
struct Query {
    bool in_liquid = false;
    bool on_ground = false;
    bool has_route = false;
    bool has_target = false;
    float wish_x = 0.0f;  // the flat heading it already wants
    float wish_z = 0.0f;
};

// What the body does about it.
struct Action {
    bool stroke = false;   // press the swim control this tick
    bool steer = false;    // a heading is being kept
    float aim_x = 0.0f;
    float aim_z = 0.0f;
    bool reset_walk_clocks = false;  // a swimmer's walking clocks mean nothing
};

[[nodiscard]] inline Action decide(const Query& query) noexcept {
    Action action;
    if (!query.in_liquid) return action;
    // The jump control IS the stroke, one a tick, which is the game's own paddle.
    action.stroke = true;
    // A swimmer is never on the ground: the stuck and blocked clocks are reset, not counted.
    action.reset_walk_clocks = !query.on_ground;
    const float length = std::sqrt(query.wish_x * query.wish_x + query.wish_z * query.wish_z);
    if (length > 1e-4f) {
        action.steer = true;
        action.aim_x = query.wish_x / length;
        action.aim_z = query.wish_z / length;
    }
    // Nothing to steer at: the stroke above floats in place, which is the game's last branch for
    // a lake wider than its shore reach.
    return action;
}

} // namespace mob_swim
} // namespace VoxelEngine

#endif // FARLANDS_MOB_SWIM_HPP
