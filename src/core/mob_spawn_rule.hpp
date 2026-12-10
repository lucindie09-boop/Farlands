#ifndef FARLANDS_MOB_SPAWN_RULE_HPP
#define FARLANDS_MOB_SPAWN_RULE_HPP

// -----------------------------------------------------------------------------
// The spawn rule: when a goblin turns up on its own, how far away it lands, and how many there may
// be.
//
// The game has no such rule. `GoblinSpawn` (src/godot_bindings/goblin_spawn.cpp) spawns only when
// something asks -- a Tools button, G, `/summon`, a spawn egg -- and its crowd spawn is the closest
// thing to a rule: a ring search out to `kSummonRings` cells, a ground band, and the player's own
// column and the occupied columns excluded. This header turns that search into a repeating
// decision, with the crowd spawn's own reach as the far edge so a goblin that arrives alone lands
// where the swarm would.
//
// The numbers below are V1's own; the game states none of them. They are here, not in
// `data/mobs.json` (the brief forbids touching that file) and not in a driver flag, so the rule
// has one home and a test.
//
// Engine-free: two integers and a bool.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace VoxelEngine {
namespace spawn_rule {

// One goblin every ten seconds, one at a time: a clock a person can count against, not a swarm.
inline constexpr int64_t kIntervalTicks = 200;
// The near edge is just past a goblin's own reach (kChaseReach 1.45 in the game's walking rules),
// so a body that turns up is not already in the player's face; the far edge is the crowd spawn's
// own ring count (kSummonRings 24, src/godot_bindings/goblin_spawn.hpp:64).
inline constexpr int32_t kMinDistanceBlocks = 8;
inline constexpr int32_t kMaxDistanceBlocks = 24;
// Four at once: enough that a fight can be lost, few enough that a walk is not a wall of bodies.
inline constexpr int32_t kCap = 4;

// What the caller knows this tick.
struct Query {
    int32_t alive = 0;        // bodies of this run's name, dead ones not counted
    int64_t tick = 0;         // the run's own 20 Hz tick
    int64_t last_spawn_tick = 0;
    bool world_settled = false;  // ground under the body's own feet
    bool player_alive = true;
};

// What to do about it. `ring` is the block distance to try first; the caller walks outward from it
// to kMaxDistanceBlocks and gives up for this interval when no column has ground.
struct Decision {
    bool spawn = false;
    int32_t ring = 0;
};

// The whole rule in one call: no spawn on the first tick after a spawn, none at the cap, none
// before the world has ground, none while the player is dead, and a ring that grows with the number
// already there so the fourth goblin does not land on the first.
inline Decision decide(const Query& query) {
    Decision out;
    if (!query.world_settled || !query.player_alive) return out;
    if (query.alive >= kCap) return out;
    if (query.tick - query.last_spawn_tick < kIntervalTicks) return out;
    // Further out for each body already there, so the second goblin does not arrive on the first.
    out.spawn = true;
    out.ring = kMinDistanceBlocks + query.alive * 4;
    if (out.ring > kMaxDistanceBlocks) out.ring = kMaxDistanceBlocks;
    return out;
}

} // namespace spawn_rule
} // namespace VoxelEngine

#endif // FARLANDS_MOB_SPAWN_RULE_HPP
