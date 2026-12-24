// The spawn rule's wiring and the loot walk. See vk_mobs.hpp.
//
// Two small things the frame loop asks of `Mobs` rather than owning itself: a goblin that turns up
// on its own (the rule is `core/mob_spawn_rule.hpp`, the ground search is `vk_mob_spawn.*`), and an
// idle body walking to something lying on the ground. Both are here, not in `vk_mobs.cpp`, so the
// loop's own file stays under the line cap and this one is the whole of the two behaviours.

#include "src/client/mobs/vk_mobs.hpp"

#include "core/mob_attributes.hpp"
#include "core/mob_hurt.hpp"
#include "src/client/render/vk_items.hpp"
#include "src/client/player/vk_player.hpp"

#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

void MobSim::spawn_if_due(const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye, double delta,
                        bool world_settled, PlayerBody* player) {
    // The rule counts ticks, the loop counts frames: accumulate the frames into ticks, so a slow
    // frame cannot spawn two and a fast one cannot skip the interval.
    spawn_accum_ += delta;
    // What the ring is measured from. The x/z is the camera's, which follows the player's eye; the
    // height is the player's own feet when the run has a body, since the camera before that sits
    // at the top of the world (y 300) where a ring search finds no ground at all -- which is what
    // the first live run of this measured, six thousand frames and no goblin. With no player body
    // the first goblin's feet are the height, so the rule still works in a run with no player.
    farlands::Vec3 reference = eye;
    if (player != nullptr && player->spawned()) {
        reference = player->position();
        reference.x = eye.x;
        reference.z = eye.z;
    } else if (!bodies_.empty()) {
        const farlands::Vec3 feet = bodies_.front()->sim.get_position();
        reference = farlands::Vec3{eye.x, feet.y + 1.6f, eye.z};
    }
    constexpr double kTick = 1.0 / 20.0;
    while (spawn_accum_ >= kTick) {
        spawn_accum_ -= kTick;
        ++spawn_tick_;
        const bool player_alive = player == nullptr || !player->dead();
        farlands::Vec3 feet{};
        if (!spawner_.update(map, reference, alive_count(), spawn_tick_, world_settled && loaded_,
                             player_alive, feet)) {
            continue;
        }
        // The name is the run's own: the one body `drive` was given. A second mob type is not what
        // the rule is for.
        const std::string name = bodies_.empty() ? std::string() : bodies_.front()->name;
        if (name.empty()) continue;
        if (!spawn_at(name, feet)) continue;
        std::printf("[v1] mob: %s spawned by the rule, %d alive\n", name.c_str(), alive_count());
        std::fflush(stdout);
    }
}

namespace {

// The game's `GoblinSpawn` constants (src/godot_bindings/goblin_spawn.hpp): one block between
// grid columns, rings out to 24, ground looked for in a band around the player's own feet, and
// the two keep-out radii -- one body's width for an occupied column, 1.5 for the player's.
constexpr float kSpacing = 1.0f;
constexpr int32_t kSummonRings = 24;
constexpr int32_t kGroundUp = 4;
constexpr int32_t kGroundDown = 8;
constexpr float kOccupiedRadius = 0.75f;
constexpr float kPlayerRadius = 1.5f;

// The game's `_ground_y`: the top solid cell of this column in the band around `feet_y`, with
// two cells of air over it. `found` false when the whole band is air or roofed.
bool column_ground(const VoxelEngine::ChunkMap& map, float x, float z, float feet_y, int32_t& out) {
    const int32_t cx = static_cast<int32_t>(std::floor(x));
    const int32_t cz = static_cast<int32_t>(std::floor(z));
    const int32_t feet = static_cast<int32_t>(std::floor(feet_y));
    const int32_t top = feet + kGroundUp;
    const int32_t bottom = feet - kGroundDown;
    for (int32_t y = top; y >= bottom; --y) {
        if (y < 0 || y >= VoxelEngine::WORLD_HEIGHT_Y - 2) continue;
        if (map.get_block_world(cx, y, cz) == static_cast<int>(VoxelEngine::BlockIDs::AIR)) continue;
        if (map.get_block_world(cx, y + 1, cz) != static_cast<int>(VoxelEngine::BlockIDs::AIR)) return false;
        if (map.get_block_world(cx, y + 2, cz) != static_cast<int>(VoxelEngine::BlockIDs::AIR)) return false;
        out = y;
        return true;
    }
    return false;
}

} // namespace

int32_t MobSim::spawn_many(int32_t count, const std::string& name, const farlands::Vec3& origin,
                         const VoxelEngine::ChunkMap* map) {
    if (count <= 0 || map == nullptr || !load()) return 0;
    if (VoxelEngine::MobRegistry::get_instance().find(name) == nullptr) return 0;
    int32_t made = 0;
    for (int32_t ring = 1; ring <= kSummonRings && made < count; ++ring) {
        // The game's `_ring`: the square of max(|dx|, |dz|) == ring, near row, far row, then
        // the two side columns between them.
        for (int32_t pass = 0; pass < 4 && made < count; ++pass) {
            const int32_t begin = pass < 2 ? -ring : -ring + 1;
            const int32_t end = pass < 2 ? ring : ring - 1;
            for (int32_t t = begin; t <= end && made < count; ++t) {
                const int32_t dx = pass < 2 ? t : (pass == 2 ? -ring : ring);
                const int32_t dz = pass < 2 ? (pass == 0 ? -ring : ring) : t;
                const float x = origin.x + static_cast<float>(dx) * kSpacing;
                const float z = origin.z + static_cast<float>(dz) * kSpacing;
                if (std::hypot(x - origin.x, z - origin.z) < kPlayerRadius) continue;
                bool occupied = false;
                for (const std::unique_ptr<MobBody>& body : bodies_) {
                    if (body->dead) continue;
                    const farlands::Vec3 at = body->drawn_position();
                    if (std::hypot(at.x - x, at.z - z) < kOccupiedRadius) {
                        occupied = true;
                        break;
                    }
                }
                if (occupied) continue;
                int32_t ground = 0;
                if (!column_ground(*map, x, z, origin.y, ground)) continue;
                const farlands::Vec3 at{x, static_cast<float>(ground) + 1.0f, z};
                // The game's `_yaw_facing_player` on the new body, in this build's own yaw
                // convention (`mob_head::yaw_to`): the model's -Z onto the mob-to-player line.
                const float dir_x = origin.x - at.x;
                const float dir_z = origin.z - at.z;
                if (!spawn_at(name, at)) continue;
                MobBody& body = *bodies_.back();
                body.facing = std::atan2(static_cast<double>(dir_x), -static_cast<double>(dir_z));
                body.facing_target = body.facing;
                ++made;
            }
        }
    }
    return made;
}

bool MobSim::loot_wish(MobBody& body, const ItemDrops& drops, const VoxelEngine::ChunkMap& map,
                     farlands::Vec3& out, int32_t& id) {
    id = 0;
    out = farlands::Vec3{};
    if (drops.count() <= 0) return false;
    // A body already holding a kept item does not go again -- the game's own stop, because a
    // goblin's main hand holds one (`goblin_loot.cpp`: main_hand_item_ set ends every errand).
    if (body.has_target || body.dead || body.main_hand > 0 || body.looting) return false;
    // The game scans every 5 ticks (`kLootScanTicks`), and the counter is the BODY's own, so
    // each body looks on its own tick in five and they do not all look together.
    if (body.loot_scan_ticks > 0) {
        --body.loot_scan_ticks;
        return false;
    }
    body.loot_scan_ticks = kLootScanTicks;
    const farlands::Vec3 feet = body.sim.get_position();
    farlands::Vec3 pile{};
    const int32_t found = drops.nearest_item(feet, kLootRange, kLootLevel, pile, &map);
    if (found <= 0) return false;
    if (loot_ignored(body, pile)) return false;
    out = pile;
    id = found;
    return true;
}

} // namespace detail
} // namespace vk1
