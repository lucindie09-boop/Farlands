// The pace rule: see mob_pace.hpp. Four numbers and one division; it is here so that the goblin
// node and V1's own mobs cannot disagree about how fast a goblin walks.

#include "core/mob_pace.hpp"

namespace VoxelEngine {
namespace mob_pace {

double speed_state_multiplier(std::string_view state) noexcept {
    if (state == "idle") return kSpeedIdle;
    if (state == "chasing") return kSpeedChasing;
    if (state == "loot") return kSpeedLoot;
    if (state == "fleeing") return kSpeedFleeing;
    return 1.0;
}

double move_speed(double movement_speed, std::string_view state) noexcept {
    return movement_speed * kBlocksPerSecond * speed_state_multiplier(state);
}

double speed_multiplier(double movement_speed, std::string_view state) noexcept {
    return move_speed(movement_speed, state) / kPlayerWalkSpeed;
}

} // namespace mob_pace
} // namespace VoxelEngine
