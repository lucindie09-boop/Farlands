// V1's item drops, the mob's half: the pile queries `DroppedItems` answers a goblin's errand
// with. See vk_items.hpp for the list itself; this file is the port of
// `src/godot_bindings/dropped_items_merge.cpp`'s nearest_item / item_position / take_one.
//
// The rules that matter and are easy to lose: the search's radius is FLAT and the height is
// a separate bound; a pile younger than `item_body::kPickupDelay` is invisible; a pile in a
// liquid cell is skipped; and `take_one` lifts exactly ONE item off the pile the errand
// named, so a nearer pile that appeared during the walk is not taken by mistake.

#include "src/client/render/vk_items.hpp"

#include "core/block_types.hpp"
#include "core/chunk_map.hpp"
#include "core/inventory.hpp"

#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

bool ItemDrops::position_of(int32_t index, farlands::Vec3& out) const {
    if (index < 0 || index >= static_cast<int32_t>(drops_.size())) {
        return false;
    }
    out = drops_[static_cast<size_t>(index)].position;
    return true;
}

bool ItemDrops::nearest(const farlands::Vec3& from, float reach, farlands::Vec3& out) const {
    float best = reach;
    bool found = false;
    for (const ItemDrop& drop : drops_) {
        const float dx = drop.position.x - from.x;
        const float dz = drop.position.z - from.z;
        const float flat = std::sqrt(dx * dx + dz * dz);
        // A pile far above or below is not what a walking body goes after: the vertical gap has
        // to be inside the same reach, or a drop on a cliff top would pull the body at a wall.
        if (std::fabs(drop.position.y - from.y) > reach) continue;
        if (flat > best) continue;
        best = flat;
        out = drop.position;
        found = true;
    }
    return found;
}

void ItemDrops::print_summary() const {
    int32_t asleep = 0;
    for (const ItemDrop& drop : drops_) {
        if (drop.asleep != 0) ++asleep;
    }
    if (drops_.empty()) {
        std::printf("[v1] drops: none (%d on their way to the chest)\n",
                    static_cast<int>(flights_.size()));
        std::fflush(stdout);
        return;
    }
    const ItemDrop& first = drops_[0];
    std::printf("[v1] drops: %d in the world, %d at rest; the first %d of block %d is at "
                "%.2f,%.2f,%.2f, age %.1f s\n",
                static_cast<int>(drops_.size()), asleep, first.count, first.block_id,
                first.position.x, first.position.y, first.position.z, first.age);
    std::fflush(stdout);
}

namespace {

// Whether a world point stands in a liquid cell, the game's `DroppedItems::in_liquid` asked
// through the block table's own `is_liquid`. `map` null answers false, which is a run with
// no world to ask -- the demo's case.
bool in_liquid(const VoxelEngine::ChunkMap* map, const farlands::Vec3& at) {
    if (map == nullptr) return false;
    const int32_t x = static_cast<int32_t>(std::floor(at.x));
    const int32_t y = static_cast<int32_t>(std::floor(at.y));
    const int32_t z = static_cast<int32_t>(std::floor(at.z));
    if (y < 0 || y >= VoxelEngine::WORLD_HEIGHT_Y) return false;
    return VoxelEngine::BlockRegistry::get_instance()
        .get_block(static_cast<VoxelEngine::BlockID>(map->get_block_world(x, y, z)))
        .is_liquid();
}

} // namespace

// `DroppedItems::nearest_index`: which pile the search answers, or -1. `only_id` narrows the
// answer to one named pile -- 0 asks for the nearest, which is what the scan wants.
int32_t ItemDrops::nearest_index(const farlands::Vec3& at, double radius, double max_dy,
                                 int32_t only_id, const VoxelEngine::ChunkMap* map) const {
    int32_t best = -1;
    double best_flat = 1e30;
    for (size_t i = 0; i < drops_.size(); ++i) {
        const ItemDrop& drop = drops_[i];
        if (only_id > 0 && drop.id != only_id) continue;
        if (drop.age < static_cast<double>(VoxelEngine::item_body::kPickupDelay)) continue;
        if (std::fabs(static_cast<double>(drop.position.y) - at.y) > max_dy) continue;
        const double dx = static_cast<double>(drop.position.x) - at.x;
        const double dz = static_cast<double>(drop.position.z) - at.z;
        const double flat = std::sqrt(dx * dx + dz * dz);
        if (flat > radius || flat >= best_flat) continue;
        if (in_liquid(map, drop.position)) continue;
        best = static_cast<int32_t>(i);
        best_flat = flat;
    }
    return best;
}

int32_t ItemDrops::nearest_item(const farlands::Vec3& at, double radius, double max_dy,
                                farlands::Vec3& out, const VoxelEngine::ChunkMap* map) const {
    const int32_t index = nearest_index(at, radius, max_dy, 0, map);
    if (index < 0) return 0;
    out = drops_[static_cast<size_t>(index)].position;
    return drops_[static_cast<size_t>(index)].id;
}

bool ItemDrops::item_position(int32_t id, farlands::Vec3& out) const {
    if (id <= 0) return false;
    for (const ItemDrop& drop : drops_) {
        if (drop.id == id) {
            out = drop.position;
            return true;
        }
    }
    return false;
}

int32_t ItemDrops::take_one(const farlands::Vec3& at, double radius, double max_dy,
                            VoxelEngine::Inventory& hand, int32_t id,
                            const VoxelEngine::ChunkMap* map) {
    const int32_t index = nearest_index(at, radius, max_dy, id, map);
    if (index < 0) return 0;
    ItemDrop& drop = drops_[static_cast<size_t>(index)];
    const int32_t block_id = drop.block_id;
    // A pile the hand cannot take stays where it lies -- the same answer take_near gives.
    if (!hand.can_add_block(static_cast<VoxelEngine::BlockID>(block_id), 1) ||
        !hand.add_block(static_cast<VoxelEngine::BlockID>(block_id), 1)) {
        return 0;
    }
    if (drop.count > 1) {
        // The pile keeps its place at the smaller count, its body rebuilt to that size --
        // the game's `set_count`.
        --drop.count;
        rebuild(index);
    } else {
        drops_.erase(drops_.begin() + index);
    }
    return block_id;
}

} // namespace detail
} // namespace vk1
