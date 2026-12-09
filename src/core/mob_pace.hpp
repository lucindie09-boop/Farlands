#ifndef FARLANDS_MOB_PACE_HPP
#define FARLANDS_MOB_PACE_HPP

// -----------------------------------------------------------------------------
// How fast a body walks, in the sim's units.
//
// A mob's `speed` in `data/mobs.json` is vanilla's movement value, not blocks a second: the
// reference multiplies it by 9.52 to get blocks a second, then divides by the player's 4.317 to
// get the `speed_multiplier` `PlayerSim` scales its move speeds by. Three numbers and a four-entry
// state table, and they lived in `src/godot_bindings/goblin_config.hpp` -- a Godot header, for a
// rule that has no engine in it. A second body (this time V1's) made the copy the thing to fix,
// so the rule is here and that header now names these.
//
// `SPEED_STATES` was a const Dictionary: a game state asks for its own pace, `idle` a quiet stroll,
// `chasing` the full pace, `loot` a little faster, `fleeing` faster still, and a state the table
// does not name walks at the mob's own pace.
// -----------------------------------------------------------------------------

#include <string_view>

namespace VoxelEngine {
namespace mob_pace {

// Blocks a second the reference's movement value of 1.0 would mean.
inline constexpr double kBlocksPerSecond = 9.52;
// The player's own walk, blocks a second: the sim's `speed_multiplier` of 1.0.
inline constexpr double kPlayerWalkSpeed = 4.317;

// The four states the reference names, and their share of the body's pace.
inline constexpr double kSpeedIdle = 0.6;
inline constexpr double kSpeedChasing = 1.0;
inline constexpr double kSpeedLoot = 1.1;
inline constexpr double kSpeedFleeing = 1.3;

// A state's own share, or 1.0 for a state the table does not name.
[[nodiscard]] double speed_state_multiplier(std::string_view state) noexcept;

// Blocks a second this body asks for in this state: `movement_speed` is the data's own value.
[[nodiscard]] double move_speed(double movement_speed, std::string_view state) noexcept;

// The sim's parameter for that pace: 1.0 is the player's own walk.
[[nodiscard]] double speed_multiplier(double movement_speed, std::string_view state) noexcept;

} // namespace mob_pace
} // namespace VoxelEngine

#endif // FARLANDS_MOB_PACE_HPP
