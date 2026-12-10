#ifndef FARLANDS_MOB_JUMP_HPP
#define FARLANDS_MOB_JUMP_HPP

// -----------------------------------------------------------------------------
// When a walking body jumps: the game's own decisions, moved out of the goblin node so V1's body
// can make them too.
//
// The rules live in `src/godot_bindings/goblin_move.cpp` (:255 hop when the next route cell is two
// away, :447 the rising corner) and their numbers in `goblin_config.hpp` (kHopLeadTicks 2.5,
// kHopMinSpeed 0.078, kRunupTicks 8, kHopRunupLimit 3, kCornerJumpLead 0.4, kCornerPress 0.6).
// That file is a Godot node, so nothing engine-free could use the decision; the numbers moved here
// unchanged, and the test asserts them against the node's own header, which is why the two cannot
// drift.
//
// The impulse is not here: a body's jump velocity is `PlayerSim`'s (JUMP_VELOCITY 0.42,
// engine/player_controller.hpp:62), the same one the player jumps with.
//
// Engine-free: plain numbers.
// -----------------------------------------------------------------------------

namespace VoxelEngine {
namespace mob_jump {

// The node's numbers, unchanged (asserted in tests/test_mob_jump.cpp against goblin_config.hpp).
inline constexpr double kHopLeadTicks = 2.5;
inline constexpr double kHopMinSpeed = 0.078;
inline constexpr int kRunupTicks = 8;
inline constexpr int kHopRunupLimit = 3;
inline constexpr double kCornerJumpLead = 0.4;
inline constexpr double kCornerPress = 0.6;

// What the body knows at the tick it decides: its pace, the rise of the next route cell (blocks,
// 0 for a flat one), how far it still is from that cell, whether the route asks it to climb, how
// long it has been pressed against something, and whether it is on the ground.
struct Query {
    double speed = 0.0;          // blocks a second, this tick's wish
    double next_rise = 0.0;      // blocks the next cell climbs
    double distance = 0.0;       // blocks to the next cell, on the ground plane
    bool route_rises = false;    // the cell after the next is higher than the next
    bool pressed = false;        // the sim says the body pushed into something
    bool on_ground = true;
    int runup_ticks = 0;         // ticks already spent running up at this step
};

// True when the body should ask the sim for a jump this tick: a flat run at a step within the lead
// distance, a corner it is pressed into, or a rise it has run up at as far as it may.
namespace detail {

// The node's test for "a flat run at a step": the route's next cell climbs, it is inside the lead
// distance, the pace is past the hop's floor, and the body has not spent its run-up.
[[nodiscard]] inline bool hop_at_step(const Query& q) {
    if (!q.on_ground || q.next_rise <= 0.0) return false;
    if (q.speed < kHopMinSpeed) return false;
    if (q.distance > q.speed * kHopLeadTicks) return false;
    return q.runup_ticks < kHopRunupLimit;
}

// The node's corner rule: pressed into something within the lead distance, with the route rising
// after it, is a corner worth a jump.
[[nodiscard]] inline bool corner_jump(const Query& q) {
    if (!q.on_ground || !q.pressed) return false;
    if (!q.route_rises) return false;
    return q.distance <= kCornerJumpLead + kCornerPress;
}

// The node's last resort: a rise it has run up at for the whole run-up window.
[[nodiscard]] inline bool runup_spent(const Query& q) {
    return q.on_ground && q.next_rise > 0.0 && q.runup_ticks >= kRunupTicks;
}

} // namespace detail

[[nodiscard]] inline bool wants_jump(const Query& query) {
    return detail::hop_at_step(query) || detail::corner_jump(query) ||
           detail::runup_spent(query);
}

} // namespace mob_jump
} // namespace VoxelEngine

#endif // FARLANDS_MOB_JUMP_HPP
