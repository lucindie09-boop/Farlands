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
namespace {

// The game's own reaches for a body and a drop: a body scans kLootRange (8.0) blocks around itself
// for a pile, and a pile closer than kLootForgottenReach (0.5) is already underfoot. 2.0 is
// kLootIgnoreReach -- how close one has to be to WIN an errand, not how far it is looked for.
constexpr float kLootReach = 8.0f;
// The game's scan interval: one look every five 20 Hz ticks (`0.25 s`).
constexpr uint64_t kLootScanTicks = 5;
constexpr float kLootAtFeet = 0.5f;

} // namespace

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

bool Mobs::loot_wish(const Body& body, const ItemDrops& drops, farlands::Vec3& out) {
    if (drops.count() <= 0) return false;
    if (body.has_target || body.dead) return false;
    const farlands::Vec3 feet = body.sim.get_position();
    farlands::Vec3 pile{};
    // The game scans every 5 ticks (`kLootScanTicks`), not every tick: the counter is the body's
    // own clock, so each body looks on one tick in five and they do not all look together.
    if ((loot_scans_++ % kLootScanTicks) != 0) return false;
    if (!drops.nearest(feet, kLootReach, pile)) return false;
    // Underfoot already: the player's own pickup, not the body's, so there is nothing to walk to.
    if (std::hypot(pile.x - feet.x, pile.z - feet.z) <= kLootAtFeet) return false;
    out = pile;
    return true;
}

} // namespace detail
} // namespace vk1
