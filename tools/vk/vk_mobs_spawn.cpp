// The spawn rule's wiring and the loot walk. See vk_mobs.hpp.
//
// Two small things the frame loop asks of `Mobs` rather than owning itself: a goblin that turns up
// on its own (the rule is `core/mob_spawn_rule.hpp`, the ground search is `vk_mob_spawn.*`), and an
// idle body walking to something lying on the ground. Both are here, not in `vk_mobs.cpp`, so the
// loop's own file stays under the line cap and this one is the whole of the two behaviours.

#include "tools/vk/vk_mobs.hpp"

#include "core/mob_hurt.hpp"
#include "tools/vk/vk_items.hpp"
#include "tools/vk/vk_player.hpp"

#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

void Mobs::spawn_if_due(const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye, double delta,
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

bool Mobs::loot_wish(Body& body, const ItemDrops& drops, const VoxelEngine::ChunkMap& map,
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
