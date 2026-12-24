// The ring search and the clock behind `Spawner`: see vk_mob_spawn.hpp.

#include "src/client/mobs/vk_mob_spawn.hpp"

#include "core/block_types.hpp"
#include "core/chunk_coords.hpp"
#include "core/mob_spawn_rule.hpp"

#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

// The ground scan's band, the game's: `kGroundUp` 4 and `kGroundDown` 8 around the player's own
// feet (src/godot_bindings/goblin_spawn.hpp:67-68), the reference height being the eye minus the
// body's own eye height here.
constexpr int32_t kGroundUp = 4;
constexpr int32_t kGroundDown = 8;
// The game's own exclusion of the player's column, in blocks (`kPlayerRadius` 1.5).
constexpr double kPlayerRadius = 1.5;

bool solid(const VoxelEngine::ChunkMap& map, int32_t x, int32_t y, int32_t z) {
    return static_cast<VoxelEngine::BlockID>(map.get_block_world(x, y, z)) !=
           VoxelEngine::BlockIDs::AIR;
}

// Where a body can stand at (x, z) looking no further than the band: the first solid cell in it,
// with two cells of air over it (a goblin is two blocks tall). False when the column holds nothing
// to stand on in the band -- a drop, a cliff, a cave under the hill.
bool stand_at(const VoxelEngine::ChunkMap& map, double x, double z, double reference_y,
              farlands::Vec3& feet) {
    const int32_t block_x = static_cast<int32_t>(std::floor(x));
    const int32_t block_z = static_cast<int32_t>(std::floor(z));
    const int32_t top = static_cast<int32_t>(std::floor(reference_y)) + kGroundUp;
    const int32_t bottom = static_cast<int32_t>(std::floor(reference_y)) - kGroundDown;
    for (int32_t y = top; y > bottom; --y) {
        if (y < 0 || y >= VoxelEngine::WORLD_HEIGHT_Y - 1) continue;
        if (!solid(map, block_x, y, block_z)) continue;
        if (solid(map, block_x, y + 1, block_z)) continue;
        if (solid(map, block_x, y + 2, block_z)) continue;
        // The cell's centre, like the game's own placement: a body dropped on a corner stands on
        // the seam between four cells, half inside a wall.
        feet = farlands::Vec3{static_cast<float>(block_x) + 0.5f,
                              static_cast<float>(y + 1) + 0.02f,
                              static_cast<float>(block_z) + 0.5f};
        return true;
    }
    return false;
}

} // namespace

void Spawner::begin(int64_t tick) {
    last_spawn_tick_ = tick;
    spawned_ = 0;
}

bool Spawner::update(const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye, int32_t alive,
                     int64_t tick, bool settled, bool player_alive, farlands::Vec3& out) {
    VoxelEngine::spawn_rule::Query query;
    query.alive = alive;
    query.tick = tick;
    query.last_spawn_tick = last_spawn_tick_;
    query.world_settled = settled;
    query.player_alive = player_alive;
    const VoxelEngine::spawn_rule::Decision decision = VoxelEngine::spawn_rule::decide(query);
    if (!decision.spawn) return false;

    // Eight compass directions, fixed order, so a run spawns the same body on the same block. Rings
    // one block wider each step, from the rule's near edge to its far one.
    constexpr double kRing[8][2] = {{0.0, -1.0},  {0.7071, -0.7071}, {1.0, 0.0},  {0.7071, 0.7071},
                                    {0.0, 1.0},   {-0.7071, 0.7071}, {-1.0, 0.0}, {-0.7071, -0.7071}};
    for (int32_t distance = decision.ring; distance <= VoxelEngine::spawn_rule::kMaxDistanceBlocks;
         ++distance) {
        for (const auto& direction : kRing) {
            const double x = static_cast<double>(eye.x) + direction[0] * distance;
            const double z = static_cast<double>(eye.z) + direction[1] * distance;
            // The player's own column, the game's `kPlayerRadius` exclusion.
            if (std::hypot(x - static_cast<double>(eye.x), z - static_cast<double>(eye.z)) <
                kPlayerRadius) {
                continue;
            }
            if (!stand_at(map, x, z, static_cast<double>(eye.y), out)) continue;
            last_spawn_tick_ = tick;
            ++spawned_;
            std::printf("[v1] spawn: goblin at %.2f,%.2f,%.2f, %d alive\n",
                        static_cast<double>(out.x), static_cast<double>(out.y),
                        static_cast<double>(out.z), alive + 1);
            std::fflush(stdout);
            return true;
        }
    }
    return false;
}

} // namespace detail
} // namespace vk1
