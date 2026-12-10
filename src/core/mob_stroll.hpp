#ifndef FARLANDS_MOB_STROLL_HPP
#define FARLANDS_MOB_STROLL_HPP

// -----------------------------------------------------------------------------
// The idle stroll: when a body with nothing to do picks a walk, and where it picks.
//
// Ported from `Goblin::stroll()`'s call site (src/godot_bindings/goblin_think.cpp:101-107) and
// its numbers (src/godot_bindings/goblin_config.hpp:47-54): a roll of 1 in 120 per tick, a
// reach of 2 to 6 blocks, and up to 4 blocks of rise for the stand point, because a stroll
// that stays on the flat never goes up a hill.
//
// Engine-free and header-only: one decision struct, one goal, no world. The caller finds the
// ground with its own scan and plans the route with its own planner.
// -----------------------------------------------------------------------------

#include <algorithm>
#include <cmath>

namespace VoxelEngine {
namespace mob_stroll {

// The game's own numbers (goblin_config.hpp:47-54).
inline constexpr double kChancePerTick = 1.0 / 120.0;
inline constexpr double kMinRadius = 2.0;
inline constexpr double kRadius = 6.0;
inline constexpr double kRise = 4.0;

// What the body knows on this tick.
struct Query {
    bool wander = true;    // the profile's ambient answer (`BehaviorPolicy::idle`)
    bool has_target = false;
    bool has_route = false;
    bool on_ground = false;
    int32_t idle_ticks = 0;  // the clock the game holds after a stroll
    int32_t ticks = 1;       // ticks this decision covers
    double roll = 1.0;       // a draw in [0, 1)
};

// True when this body rolls a stroll now: idle, grounded, free of a route or a target, allowed
// to wander, and the roll under the chance the ticks are worth. A frame rate cannot make a body
// stroll more, because the chance is per tick and scaled by `ticks`.
[[nodiscard]] inline bool due(const Query& query) noexcept {
    if (!query.wander || query.has_target || query.has_route || !query.on_ground) return false;
    if (query.idle_ticks > 0 || query.ticks <= 0) return false;
    const double chance = std::min(1.0, kChancePerTick * static_cast<double>(query.ticks));
    return query.roll >= 0.0 && query.roll < chance;
}

// Where the body walks to: a bearing and a reach, on the ground the caller finds. The reach is
// kept inside the game's own two numbers, so a bad caller cannot ask for a stroll halfway across
// the world.
struct Goal {
    double x = 0.0;
    double z = 0.0;
    double rise = 0.0;  // how far above the feet the stand point may be
};

[[nodiscard]] inline Goal pick(double feet_x, double feet_z, double angle_radians,
                               double reach) noexcept {
    const double clamped = std::clamp(reach, kMinRadius, kRadius);
    Goal goal;
    goal.x = feet_x + std::cos(angle_radians) * clamped;
    goal.z = feet_z - std::sin(angle_radians) * clamped;
    goal.rise = kRise;
    return goal;
}

// After a stroll the game holds the clock before the next roll (goblin_think.cpp:76). This is
// the body's own wait, in ticks: one stroll, then a rest longer than the walk took.
inline constexpr int32_t kRestTicks = 60;

} // namespace mob_stroll
} // namespace VoxelEngine

#endif // FARLANDS_MOB_STROLL_HPP
