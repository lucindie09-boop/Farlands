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

#include "src/client/mobs/vk_mobs.hpp"

#include "src/client/render/vk_items.hpp"
#include "src/client/mobs/vk_mob_route.hpp"
#include "src/client/mobs/vk_nav_trace.hpp"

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

void MobSim::finish_death(MobBody& body, ItemDrops& drops) {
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

void MobSim::take_loot(MobBody& body, ItemDrops& drops, const VoxelEngine::ChunkMap* map) {
    if (body.dead) return;
    // The look: three seconds standing with the item IN THE MAIN HAND before the keep/throw
    // decision. The game puts it there at the take (`goblin_loot.cpp`: `main_hand_item_ = id`
    // before `_set_inspect_pose(true)`), and the model draws and raises whatever
    // `main_hand_item` says -- so this block runs before the `main_hand > 0` stop below, or
    // the look would never end.
    if (body.inspect_ticks > 0) {
        --body.inspect_ticks;
        if (body.inspect_ticks > 0) return;
        const int32_t id = body.loot_taken;
        const int32_t count = body.loot_taken_count;
        body.loot_taken = 0;
        body.loot_taken_count = 0;
        if (id <= 0) {
            body.main_hand = 0;
            return;
        }
        const int32_t torch = torch_id(*body.attributes);
        switch (VoxelEngine::mob_loot::decide(is_tool_id(id), torch > 0 && id == torch,
                                              body.offhand <= 0)) {
            case VoxelEngine::mob_loot::Decision::kKeepTorchOffhand:
                body.main_hand = 0;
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
                body.main_hand = 0;
                const farlands::Vec3 feet = body.sim.get_position();
                const farlands::Vec3 at{feet.x, feet.y + 1.0f, feet.z};
                drops.spawn_scattered(id, count, at);
                body.loot_hand.clear();
                // The rejection is remembered by position for the cooldown (`decide_loot`):
                // the goblin does not pick its own reject straight back up.
                body.loot_ignore_at = at;
                body.loot_ignore_until = body.fight_tick + kLootIgnoreTicks;
                body.loot_ignore_reach = kLootIgnoreReach;
                std::printf("[v1] mob: %s throws the %s back\n", body.name.c_str(), name_of(id));
                char buf[192];
                std::snprintf(buf, sizeof(buf), "LOOT %s threw %s back at %.2f,%.2f,%.2f",
                              body.name.c_str(), name_of(id), static_cast<double>(at.x),
                              static_cast<double>(at.y), static_cast<double>(at.z));
                nav_trace::say(buf);
                break;
            }
        }
        std::fflush(stdout);
        return;
    }
    if (body.main_hand > 0) return;
    // The take (`goblin_loot.cpp`'s take gate): the pile the errand NAMED, the game's own two
    // reaches asked from the feet, and only while standing on the ground. The reach is the
    // GATE, not the take's own filter -- `loot_travel` asks `take_one` only inside it, so a
    // pile still walked to is not an empty answer that cancels the errand every tick.
    // Exactly one item comes out of it -- `take_one`, not the player's whole-pile pickup.
    if (body.loot_target_id <= 0 || body.main_hand > 0) return;
    const farlands::Vec3 feet = body.sim.get_position();
    if (!body.sim.is_on_floor()) return;
    farlands::Vec3 pile{};
    if (!drops.item_position(body.loot_target_id, pile)) return;
    const double flat = std::hypot(static_cast<double>(pile.x) - feet.x,
                                   static_cast<double>(pile.z) - feet.z);
    const double dy = static_cast<double>(pile.y) - feet.y;
    if (!VoxelEngine::mob_loot::in_reach(flat, dy)) return;
    const int32_t taken_id = drops.take_one(feet, kLootReach, kLootTakeHeight, body.loot_hand,
                                            body.loot_target_id, map);
    if (taken_id <= 0) {
        // The pile moved out of the take between the gate and the call, or its cell turned
        // liquid. Do not remember the point: the pile may be one step away, and a point memory
        // is what used to hide a live pile for ten seconds.
        {
            char buf[192];
            std::snprintf(buf, sizeof(buf),
                          "LOOT %s take came back empty at %.2f,%.2f,%.2f pile %.2f,%.2f,%.2f",
                          body.name.c_str(), static_cast<double>(feet.x),
                          static_cast<double>(feet.y), static_cast<double>(feet.z),
                          static_cast<double>(pile.x), static_cast<double>(pile.y),
                          static_cast<double>(pile.z));
            nav_trace::say(buf);
        }
        body.looting = false;
        body.loot_target_id = 0;
        body.loot_deadline = 0;
        body.loot_near_until = 0;
        body.loot_repath_ticks = 0;
        body.route.clear();
        body.route_at = 0;
        body.route_job = 0;
        body.loot_route_length = 0.0f;
        body.loot_scan_ticks = 0;
        return;
    }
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
    // In the hand at once, the way the game has it (`main_hand_item_ = id`): the item is drawn
    // there and the main arm rises to look at it for the three seconds.
    body.main_hand = id;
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
    // `take_up`: the errand is over the moment the item is in hand -- every clock it kept goes
    // with it, and the look's three seconds own the body until the keep/throw decision.
    body.looting = false;
    body.loot_target_id = 0;
    body.route.clear();
    body.route_at = 0;
    body.route_job = 0;
    body.loot_deadline = 0;
    body.loot_near_until = 0;
    body.loot_repath_ticks = 0;
    body.loot_route_length = 0.0f;
    std::printf("[v1] mob: %s looted %d %s\n", body.name.c_str(), count, name_of(id));
    {
        char buf[192];
        std::snprintf(buf, sizeof(buf), "LOOT %s took %s x%d at %.2f,%.2f,%.2f",
                      body.name.c_str(), name_of(id), static_cast<int>(count),
                      static_cast<double>(feet.x), static_cast<double>(feet.y),
                      static_cast<double>(feet.z));
        nav_trace::say(buf);
    }
    std::fflush(stdout);
}

void MobSim::loot_answered(MobBody& body) {
    const bool found = !body.route.empty();
    if (body.loot_announce) {
        // The errand's opening line, deferred from the ask to the answer: the plan's own
        // length when a route landed, the straight distance when nothing could be planned
        // -- the pile is where nothing can stand, which the deadline and near-miss exist for.
        body.loot_announce = false;
        float length = std::hypot(body.loot_target.x - body.loot_start.x,
                                  body.loot_target.z - body.loot_start.z);
        const char* how = "straight";
        if (found) {
            length = 0.0f;
            farlands::Vec3 from = body.loot_start;
            for (const farlands::Vec3& way : body.route) {
                length += std::hypot(way.x - from.x, way.z - from.z);
                from = way;
            }
            how = "by its route";
            body.giveup.replans += 1;
            body.giveup.last_reason = "pile moved";
        }
        body.loot_route_length = length;
        std::printf("[v1] loot: %s walks %.2f blocks %s to the pile at %.2f,%.2f,%.2f\n",
                    body.name.c_str(), static_cast<double>(length), how,
                    static_cast<double>(body.loot_target.x),
                    static_cast<double>(body.loot_target.y),
                    static_cast<double>(body.loot_target.z));
        std::fflush(stdout);
        return;
    }
    // A re-plan's answer: the pile it was asked for becomes the route's own point, so the
    // next move check compares against where the route actually goes.
    if (found) {
        body.loot_path_to = body.route_goal;
        body.giveup.replans += 1;
        body.giveup.last_reason = "pile moved";
    }
}

void MobSim::loot_forget(MobBody& body, ItemDrops& drops, farlands::Vec3 at, double reach) {
    // BY VALUE, and it matters: every caller passes the pile's own position, and cancel_loot
    // clears the fields below -- a const& would follow them there and remember the wrong point
    // (`goblin_loot.cpp`'s own note on the same trap).
    {
        char buf[192];
        std::snprintf(buf, sizeof(buf), "LOOT %s forgot pile at %.2f,%.2f,%.2f reach=%.1f",
                      body.name.c_str(), static_cast<double>(at.x), static_cast<double>(at.y),
                      static_cast<double>(at.z), reach);
        nav_trace::say(buf);
    }
    cancel_loot(body, drops);
    body.loot_ignore_at = at;
    body.loot_ignore_until = body.fight_tick + kLootIgnoreTicks;
    body.loot_ignore_reach = reach;
}

bool MobSim::loot_ignored(const MobBody& body, const farlands::Vec3& at) const {
    if (body.loot_ignore_reach <= 0.0 || body.fight_tick >= body.loot_ignore_until) {
        return false;
    }
    const double dx = static_cast<double>(at.x) - body.loot_ignore_at.x;
    const double dy = static_cast<double>(at.y) - body.loot_ignore_at.y;
    const double dz = static_cast<double>(at.z) - body.loot_ignore_at.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz) <= body.loot_ignore_reach;
}

void MobSim::cancel_loot(MobBody& body, ItemDrops& drops) {
    if (!body.looting && body.inspect_ticks == 0 && body.loot_target_id <= 0) return;
    if (body.inspect_ticks > 0 && body.loot_taken > 0) {
        // An interruption never leaves an undecided item in a hand: it goes back on the ground
        // where the body stands (`_cancel_loot`).
        const farlands::Vec3 feet = body.sim.get_position();
        drops.spawn_scattered(body.loot_taken, body.loot_taken_count,
                              farlands::Vec3{feet.x, feet.y + 1.0f, feet.z});
        std::printf("[v1] mob: %s dropped the undecided %s back\n", body.name.c_str(),
                    name_of(body.loot_taken));
        body.loot_taken = 0;
        body.loot_taken_count = 0;
        body.main_hand = 0;
    }
    body.looting = false;
    body.loot_target_id = 0;
    body.loot_deadline = 0;
    body.loot_near_until = 0;
    body.loot_repath_ticks = 0;
    body.inspect_ticks = 0;
    body.route.clear();
    body.route_at = 0;
    body.route_job = 0;
    body.loot_announce = false;
    body.loot_route_length = 0.0f;
    std::fflush(stdout);
}

void MobSim::loot_errand(MobBody& body, const VoxelEngine::ChunkMap& map, const farlands::Vec3& feet,
                       const VoxelEngine::mob_loop::Step& step, ItemDrops& drops) {
    // A fight is not an errand (`goblin_think.cpp`: `_update_enemy`, then `_cancel_loot`).
    if (step.chase || step.flee || step.press) {
        if (body.looting || body.inspect_ticks > 0 || body.loot_target_id > 0) {
            cancel_loot(body, drops);
        }
        return;
    }
    // The look owns the tick for its three seconds: no scan, no errand, no stroll behind it.
    const bool inspecting = body.inspect_ticks > 0;
    take_loot(body, drops, &map);
    if (inspecting) return;

    // The pile the errand named, refreshed every tick: a dropped item is a rigid body and can
    // roll, slide and fall after the scan chooses it (`refresh_loot_target`). Gone means the
    // errand is over and the next scan may start fresh.
    farlands::Vec3 pile{};
    const bool have =
        body.loot_target_id > 0 && drops.item_position(body.loot_target_id, pile);
    if (!have) {
        if (body.looting) {
            body.looting = false;
            body.loot_target_id = 0;
            body.route.clear();
            body.route_at = 0;
            body.route_job = 0;
            body.loot_route_length = 0.0f;
        }
        int32_t id = 0;
        farlands::Vec3 found{};
        if (loot_wish(body, drops, map, found, id)) {
            // `start_loot`: the errand, its budget and the plan that walks it.
            body.looting = true;
            body.loot_target_id = id;
            body.loot_target = found;
            body.loot_path_to = found;
            body.loot_start = feet;
            body.loot_deadline = body.fight_tick + kLootErrandTicks;
            body.loot_near_until = 0;
            body.loot_repath_ticks = 0;
            body.route.clear();
            body.route_at = 0;
            // A stroll job still out is dropped unclaimed: the errand's own ask replaces it,
            // and its answer would otherwise stroll the body mid-errand.
            body.route_job = 0;
            // The opening line waits for the answer (`loot_answered`): the ask is a job
            // now, so "walks N blocks" prints when the route lands, not at the ask. A
            // refused ask answers straight away, the same line with the straight distance.
            body.loot_announce = true;
            if (!ask_route(body, map, feet, found, "loot", kLootExpansions, kLootPlanMs, 1)) {
                // `start_loot`'s own answer to a refused ask: nothing was asked, so there is
                // no errand -- the pile is forgotten, not stood on. Without this a crowd
                // that saturates the planner's admission cap leaves every refused goblin
                // staring at the pile until the ten-second deadline, again and again.
                loot_forget(body, drops, found, kLootIgnoreReach);
            }
        }
        return;
    }

    // `loot_travel`: the head stays on the pile, the repath keeps the route on it, and the
    // errand has a deadline.
    body.loot_target = pile;
    if (body.loot_repath_ticks > 0) --body.loot_repath_ticks;
    if (body.loot_repath_ticks == 0) {
        // Only re-ask when the answer could differ: the pile has moved since the route's own
        // point by more than kLootRepathMove. A refused ask leaves the old point, so the
        // cooldown ends with another try rather than with a route that never existed.
        const double dx = static_cast<double>(pile.x) - body.loot_path_to.x;
        const double dy = static_cast<double>(pile.y) - body.loot_path_to.y;
        const double dz = static_cast<double>(pile.z) - body.loot_path_to.z;
        if (std::sqrt(dx * dx + dy * dy + dz * dz) > kLootRepathMove) {
            body.loot_repath_ticks = kLootRepathTicks;
            // The old route is walked until the answer lands; a refused ask leaves the old
            // point, so the cooldown ends with another try rather than no route at all.
            if (body.route_job == 0) {
                ask_route(body, map, feet, pile, "loot", kLootExpansions, kLootPlanMs, 1);
            }
        }
    }
    // Standing at the pile's own column with nothing left to walk and the take still out of
    // band: one second of standing on it is the answer, and the spot is remembered at the
    // PILE's own point so a reachable neighbour is not hidden with it.
    const float flat = std::hypot(pile.x - feet.x, pile.z - feet.z);
    const bool route_empty = body.route_at >= body.route.size();
    if (flat <= kLootReach && route_empty && body.sim.is_on_floor()) {
        if (body.loot_near_until == 0) {
            body.loot_near_until = body.fight_tick + kLootNearMissTicks;
        } else if (body.fight_tick >= body.loot_near_until) {
            loot_forget(body, drops, pile, kLootForgottenReach);
            return;
        }
    } else {
        body.loot_near_until = 0;
    }
    if (body.fight_tick >= body.loot_deadline) {
        // Ten seconds without arriving is an errand that is not going to happen.
        loot_forget(body, drops, pile, kLootIgnoreReach);
        return;
    }

    // The walk is the steer's own (`vk_mob_steer.cpp`): it ran above while the route had
    // cells left, so its wish -- the slide, the corner press, the hop -- is already
    // `body.wish`. With nothing left to walk the errand stands on the pile, the game's
    // own answer for a pile nothing can stand on.
    if (route_empty) body.wish = farlands::Vec3{};
    body.state = "looting";
}

} // namespace detail
} // namespace vk1
