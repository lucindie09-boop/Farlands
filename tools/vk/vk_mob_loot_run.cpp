// V1's mob loot run: the death's drop, the walk to the pile, the take and the keep/throw look.
//
// Split out of vk_mob_fight.cpp when that file reached the line cap, along the responsibility the
// split should follow: vk_mob_fight.cpp owns the fight a body is in (notice, chase, give-up,
// swing), and this file owns what happens to the ground under it -- the table's roll on death, the
// kit that goes with it, and the errand an idle body makes to a pile.
//
// The rules are the game's and already in `src/core`: `mob_loop::loot_table_for` names the table,
// `LootRegistry::roll` rolls it, `mob_loot::in_reach` gates the take and `mob_loot::decide` answers
// what happens to what came out of it. What is here is the order and the walk.

#include "tools/vk/vk_mobs.hpp"

#include "tools/vk/vk_items.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include "core/loot_table.hpp"
#include "core/mob_equipment.hpp"
#include "core/mob_loot.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

// The id a loot drop's name stands for: blocks first, then items, which is the order the
// game's own name resolution uses (`core/crafting.cpp`).
int32_t id_of(const std::string& name) {
    const VoxelEngine::BlockID block =
        VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name(name.c_str());
    if (block != VoxelEngine::BlockIDs::AIR) return block;
    return VoxelEngine::ItemRegistry::get_instance().get_item_id_by_name(name.c_str());
}

// What an id is called: a block's own name first, then an item's, the order `id_of` resolves in.
const char* name_of(int32_t id) {
    const VoxelEngine::BlockType& block =
        VoxelEngine::BlockRegistry::get_instance().get_block(
            static_cast<VoxelEngine::BlockID>(id));
    // A block named "air" is not a name: ids below the last block are items, and the item table
    // resolves in the same number space, so one that landed here reads as air until the second
    // table is asked.
    if (block.name != nullptr && std::strcmp(block.name, "air") != 0) return block.name;
    const char* item = VoxelEngine::ItemRegistry::get_instance().get_item_name(
        static_cast<VoxelEngine::BlockID>(id));
    return item != nullptr ? item : "";
}

bool is_tool_id(int32_t id) {
    const VoxelEngine::ItemToolStats* tool = VoxelEngine::ItemRegistry::get_instance()
                                                 .get_item_tool(static_cast<VoxelEngine::BlockID>(id));
    return tool != nullptr && tool->is_tool();
}

// The id this body treats as the torch for its offhand: the item its own entry names, resolved
// the same way `roll_kit` does (`goblin_loot.cpp:202-210`).
int32_t torch_id(const VoxelEngine::MobAttributes& attributes) {
    if (attributes.offhand_item.empty()) return 0;
    const VoxelEngine::BlockID block =
        VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name(
            attributes.offhand_item.c_str());
    if (block != VoxelEngine::BlockIDs::AIR) return block;
    return VoxelEngine::ItemRegistry::get_instance().get_item_id_by_name(
        attributes.offhand_item.c_str());
}

} // namespace

void Mobs::finish_death(Body& body, ItemDrops& drops) {
    if (body.dead) return;
    const farlands::Vec3 feet = body.sim.get_position();
    // The death and the loot, through the game's own table: `LootRegistry::roll` on the mob's
    // name, and each drop becomes one of V1's piles at the body's feet.
    const std::vector<VoxelEngine::LootDrop> loot = VoxelEngine::LootRegistry::get_instance().roll(
        VoxelEngine::mob_loop::loot_table_for(body.name.c_str()), rng_);
    std::printf("[v1] mob: %s died at %.2f,%.2f,%.2f -- %d loot drop%s\n", body.name.c_str(),
                static_cast<double>(feet.x), static_cast<double>(feet.y),
                static_cast<double>(feet.z), static_cast<int>(loot.size()),
                loot.size() == 1 ? "" : "s");
    const farlands::Vec3 at{feet.x, feet.y + 0.5f, feet.z};
    // The game's `spawn_at`, not a straight lift: every pile gets its own way out and its own pop
    // and spin, so a death's loot scatters the way the game's does (`DroppedItems::spawn_at`).
    for (const VoxelEngine::LootDrop& drop : loot) {
        const int32_t id = id_of(drop.item);
        std::printf("[v1] mob: %s leaves %s x%d (id %d)\n", body.name.c_str(), drop.item.c_str(),
                    drop.count, id);
        if (id != VoxelEngine::BlockIDs::AIR) drops.spawn_scattered(id, drop.count, at);
    }
    // What the body carried goes down with it: a kept tool or a torch is one pile each, and the
    // count is the line a run reads.
    int32_t carried = 0;
    if (body.main_hand > 0) {
        drops.spawn_scattered(body.main_hand, 1, at);
        ++carried;
    }
    if (body.offhand > 0) {
        drops.spawn_scattered(body.offhand, 1, at);
        ++carried;
    }
    if (carried > 0) {
        std::printf("[v1] mob: %s dropped %d item(s)\n", body.name.c_str(), carried);
    }
    std::fflush(stdout);
    body.dead = true;
}

void Mobs::take_loot(Body& body, ItemDrops& drops) {
    if (body.main_hand > 0 || body.dead) return;
    // The look: three seconds standing with the item before the keep/throw decision.
    if (body.inspect_ticks > 0) {
        --body.inspect_ticks;
        if (body.inspect_ticks > 0) return;
        const int32_t id = body.loot_taken;
        const int32_t count = body.loot_taken_count;
        body.loot_taken = 0;
        body.loot_taken_count = 0;
        if (id <= 0) return;
        const int32_t torch = torch_id(*body.attributes);
        switch (VoxelEngine::mob_loot::decide(is_tool_id(id), torch > 0 && id == torch,
                                              body.offhand <= 0)) {
            case VoxelEngine::mob_loot::Decision::kKeepTorchOffhand:
                body.offhand = id;
                body.loot_hand.clear();
                std::printf("[v1] mob: %s keeps the %s in its offhand\n", body.name.c_str(),
                            name_of(id));
                break;
            case VoxelEngine::mob_loot::Decision::kKeep:
                body.main_hand = id;
                body.loot_hand.clear();
                std::printf("[v1] mob: %s keeps the %s (a tool)\n", body.name.c_str(),
                            name_of(id));
                break;
            case VoxelEngine::mob_loot::Decision::kThrowBack: {
                const farlands::Vec3 feet = body.sim.get_position();
                const farlands::Vec3 at{feet.x, feet.y + 1.0f, feet.z};
                drops.spawn_scattered(id, count, at);
                body.loot_hand.clear();
                std::printf("[v1] mob: %s throws the %s back\n", body.name.c_str(), name_of(id));
                break;
            }
        }
        std::fflush(stdout);
        return;
    }
    // The take: one pile in the game's own two reaches, into a hand rather than a pack.
    const farlands::Vec3 feet = body.sim.get_position();
    farlands::Vec3 pile{};
    if (!drops.nearest(feet, static_cast<float>(VoxelEngine::mob_loot::kReach), pile)) return;
    if (!VoxelEngine::mob_loot::in_reach(std::hypot(pile.x - feet.x, pile.z - feet.z),
                                         static_cast<double>(feet.y) - static_cast<double>(pile.y))) {
        return;
    }
    const int32_t before = drops.count();
    drops.take_near(feet, body.loot_hand);
    if (drops.count() >= before) return;
    int32_t id = 0;
    int32_t count = 0;
    for (int32_t slot = 0; slot < VoxelEngine::Inventory::HOTBAR_SIZE && id == 0; ++slot) {
        const VoxelEngine::InventorySlot& held = body.loot_hand.get_hotbar_slot(slot);
        if (!held.is_empty()) {
            id = held.block_id;
            count = held.count;
        }
    }
    for (int32_t slot = 0; slot < VoxelEngine::Inventory::INVENTORY_SIZE && id == 0; ++slot) {
        const VoxelEngine::InventorySlot& held = body.loot_hand.get_inventory_slot(slot);
        if (!held.is_empty()) {
            id = held.block_id;
            count = held.count;
        }
    }
    if (id <= 0) return;
    body.loot_taken = id;
    body.loot_taken_count = count;
    body.inspect_ticks = VoxelEngine::mob_loot::kInspectTicks;
    // The errand's own line: how far the body walked to reach the pile, and what it took off the
    // ground there. `loot_route_length` is the plan's length (or the straight distance when no
    // field could be built), set when the errand started.
    // The ground the errand covered: from where it started walking to the pile it took. The
    // plan's length is not that number -- a re-plan from the last waypoint is short while the walk
    // that led there was not.
    const float walked = std::hypot(body.loot_target.x - body.loot_start.x,
                                    body.loot_target.z - body.loot_start.z);
    std::printf("[v1] loot: %s walked %.2f blocks to the pile and took %d item(s)\n",
                body.name.c_str(), static_cast<double>(walked), static_cast<int>(count));
    body.looting = false;
    body.route.clear();
    body.route_at = 0;
    body.loot_route_length = 0.0f;
    std::printf("[v1] mob: %s looted %d %s\n", body.name.c_str(), count, name_of(id));
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
