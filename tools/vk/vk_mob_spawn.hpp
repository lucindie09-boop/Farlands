#ifndef FARLANDS_VK_MOB_SPAWN_HPP
#define FARLANDS_VK_MOB_SPAWN_HPP

// -----------------------------------------------------------------------------
// Goblins that turn up on their own.
//
// The decision is the game's rule as a header, `src/core/mob_spawn_rule.hpp`: an interval, a cap,
// a near and a far distance. This file is the part that needs a world -- the ring search that turns
// "eight blocks out" into a column with ground and two blocks of air over it -- and the clock that
// honours the interval.
//
// The search is the game's crowd spawn's, cut down to one body: rings outward from the player,
// compass directions in a fixed order, the player's own column excluded. The game also skips a
// column another body already stands on (`kOccupiedRadius` 0.75); this side does not need to, because
// a goblin it makes is never nearer than `kMinDistanceBlocks` (8) and the bodies it makes stand
// beside the player.
//
// No random, no clock read: the direction order and the ring step are fixed, so two runs of the same
// seed spawn on the same ticks at the same blocks.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/chunk_map.hpp"

#include <cstdint>

namespace vk1 {
namespace detail {

class Spawner {
public:
    // Starts the clock at `tick`: the first goblin turns up one interval after the run begins, not
    // on its first frame.
    void begin(int64_t tick);

    // One 20 Hz tick. True when a goblin should turn up, and `out` is the feet position it stands
    // on. `alive` is the count of living bodies, `eye` the player's eye, `settled` whether the world
    // has ground under the body.
    //
    // A decision with no column to stand on is not a spawn: the clock does not move and the next
    // tick looks again.
    bool update(const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye, int32_t alive,
                int64_t tick, bool settled, bool player_alive, farlands::Vec3& out);

    // How many bodies this run has made, for the run's own line.
    [[nodiscard]] int32_t spawned() const { return spawned_; }

private:
    int64_t last_spawn_tick_ = 0;
    int32_t spawned_ = 0;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOB_SPAWN_HPP
