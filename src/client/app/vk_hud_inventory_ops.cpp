// The inventory screen's rules: the 2x2 craft grid's preview and take, the 36 slots'
// clicks, drops, gathers and wheel transfers. Split from `vk_hud_inventory.cpp`, which
// keeps the drawing; the slot geometry is `ui/inventory_layout.hpp`, the click rules are
// `ui/craft_cells.hpp` and the recipes are `core/crafting.hpp`.

#include "src/client/app/vk_hud.hpp"

#include "src/client/ui/vk_hud_internal.hpp"

#include "ui/inventory_layout.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {

using namespace hud_detail;

void HudScreens::craft_cells_state(VoxelEngine::CraftCellState* out) const {
    for (int32_t i = 0; i < 4; ++i) {
        const bool filled = farlands::ui::craft_cells::holding(craft_[i]);
        out[i].id = filled ? static_cast<VoxelEngine::BlockID>(craft_[i].id)
                           : VoxelEngine::BlockIDs::AIR;
        out[i].count = filled ? craft_[i].count : 0;
    }
}

const VoxelEngine::CraftingRecipe* HudScreens::craft_preview() const {
    VoxelEngine::CraftCellState cells[4];
    craft_cells_state(cells);
    return VoxelEngine::match_grid(recipes_, cells, 2);
}

bool HudScreens::take_output() {
    const VoxelEngine::CraftingRecipe* recipe = preview_;
    if (recipe == nullptr) {
        return false;
    }
    const int32_t result_id = static_cast<int32_t>(recipe->result.block_id);
    if (farlands::ui::craft_cells::holding(hand_) && hand_.id != result_id) {
        return false;
    }
    if (hand_.count + recipe->result.count > kMaxStack) {
        return false;
    }
    VoxelEngine::CraftCellState cells[4];
    craft_cells_state(cells);
    if (!VoxelEngine::consume_grid(*recipe, cells, 2)) {
        return false;
    }
    // What the craft is about to spend, for the shatter it triggers: the cells' ids and
    // counts before the write, and the result the preview was showing.
    int32_t before_ids[4] = {};
    int32_t before_counts[4] = {};
    for (int32_t i = 0; i < 4; ++i) {
        before_ids[i] = craft_[i].id;
        before_counts[i] = craft_[i].count;
    }
    for (int32_t i = 0; i < 4; ++i) {
        craft_[i].id = static_cast<int32_t>(cells[i].id);
        craft_[i].count = cells[i].count;
        if (cells[i].count <= 0) farlands::ui::craft_cells::clear(craft_[i]);
    }
    hand_.id = result_id;
    hand_.count += recipe->result.count;
    // Re-evaluate against the deducted grid after the write: the next take (a
    // shift-click's craft-all) must see the grid as it now is.
    preview_ = craft_preview();
    // The spent cells and the preview itself come apart where they were drawn.
    for (int32_t i = 0; i < 4; ++i) {
        if (before_counts[i] > 0 && craft_[i].count <= 0 && before_ids[i] > 0) {
            hud_->fx_.spend_craft_icon(i, before_ids[i]);
        }
    }
    if (result_id > 0 && preview_ == nullptr) {
        hud_->fx_.spend_craft_icon(farlands::ui::inventory_layout::kCraftOutput, result_id);
    }
    return true;
}

void HudScreens::click_slot(VoxelEngine::Inventory& inventory, int32_t slot, bool right,
                            int& held_block) {
    const bool hotbar = slot < VoxelEngine::Inventory::HOTBAR_SIZE;
    const VoxelEngine::InventorySlot& current =
        hotbar ? inventory.get_hotbar_slot(slot)
               : inventory.get_inventory_slot(slot - VoxelEngine::Inventory::HOTBAR_SIZE);
    farlands::ui::craft_cells::Stack cell{};
    cell.id = current.count > 0 ? current.block_id : 0;
    cell.count = current.count;
    if (right) {
        farlands::ui::craft_cells::right_click(cell, hand_, kMaxStack);
    } else {
        farlands::ui::craft_cells::left_click(cell, hand_, kMaxStack);
    }
    const int32_t id = cell.count > 0 ? cell.id : 0;
    const int32_t count = cell.count > 0 ? cell.count : 0;
    const VoxelEngine::BlockID block_id = static_cast<VoxelEngine::BlockID>(id);
    if (hotbar) {
        inventory.set_hotbar_slot(slot, block_id, count);
    } else {
        inventory.set_inventory_slot(slot - VoxelEngine::Inventory::HOTBAR_SIZE, block_id,
                                     count);
    }
    held_block = static_cast<int>(inventory.get_selected_block());
}

void Hud::request_drop(VoxelEngine::Inventory& inventory, int32_t slot, bool whole) {
    if (slot < 0) {
        return;
    }
    const bool hotbar = slot < VoxelEngine::Inventory::HOTBAR_SIZE;
    if (!hotbar && slot >= VoxelEngine::Inventory::HOTBAR_SIZE +
                               VoxelEngine::Inventory::INVENTORY_SIZE) {
        return;
    }
    const int32_t pack_slot = hotbar ? slot : slot - VoxelEngine::Inventory::HOTBAR_SIZE;
    const VoxelEngine::InventorySlot& current =
        hotbar ? inventory.get_hotbar_slot(pack_slot)
               : inventory.get_inventory_slot(pack_slot);
    if (current.is_empty()) {
        return;
    }
    // Read the block and count before the write: the slot reference aliases the array
    // being written.
    const int32_t id = current.block_id;
    const int32_t have = current.count;
    const int32_t count = whole ? have : 1;
    const VoxelEngine::BlockID block_id = static_cast<VoxelEngine::BlockID>(id);
    if (hotbar) {
        inventory.set_hotbar_slot(pack_slot, block_id, have - count);
    } else {
        inventory.set_inventory_slot(pack_slot, block_id, have - count);
    }
    requests_.drop.any = true;
    requests_.drop.block_id = id;
    requests_.drop.slot = slot;
    requests_.drop.count = count;
    // The icon leaves the slot it came from, the way the hotbar throws it. The pack's
    // slots are on a panel the throw would have to cross; a bar slot is the one a press
    // drops from.
    if (hotbar && id > 0) {
        float strip_x = 0.0f;
        float strip_y = 0.0f;
        hotbar_origin(strip_x, strip_y);
        const float cx = strip_x + (1.0f + 20.0f * static_cast<float>(slot) + 10.0f) * scale_;
        const float cy = strip_y + (1.0f + 10.0f) * scale_;
        throw_icon(id, cx, cy, 16.0f * scale_);
        std::printf("[v1] icon throw: block %d from slot %d, %d piece(s) in the air\n", id, slot,
                    fx_.thrown_count());
        if (have - count <= 0) {
            // The slot emptying is NOT the spent-stack shatter: the icon that went was this
            // one, not one destroyed in place.
            fx_.note_thrown_slot(slot);
        }
    }
    std::printf("[v1] drop: slot %d x%d (block %d)\n", slot, count, id);
    std::fflush(stdout);
}

void HudScreens::collect_matching(VoxelEngine::Inventory& inventory, int& held_block) {
    if (!farlands::ui::craft_cells::holding(hand_)) {
        return;
    }
    const int32_t id = hand_.id;
    int32_t moved = 0;
    // The 36 slots, then the grid: the collection sweep covers both.
    for (int32_t slot = 0;
         slot < VoxelEngine::Inventory::HOTBAR_SIZE + VoxelEngine::Inventory::INVENTORY_SIZE;
         ++slot) {
        if (hand_.count >= kMaxStack) break;
        const int32_t have = inv_slot_count(inventory, slot);
        if (id <= 0 || inv_slot_id(inventory, slot) != id || have <= 0) continue;
        const int32_t take = std::min(have, kMaxStack - hand_.count);
        hand_.count += take;
        inv_store(inventory, slot, have - take <= 0 ? 0 : id, have - take);
        moved += take;
    }
    for (int32_t cell = 0; cell < 4; ++cell) {
        if (hand_.count >= kMaxStack) break;
        farlands::ui::craft_cells::Stack& slot = craft_[cell];
        if (slot.count <= 0 || slot.id != id) continue;
        const int32_t take = std::min(static_cast<int32_t>(slot.count),
                                      kMaxStack - hand_.count);
        hand_.count += take;
        slot.count -= take;
        moved += take;
        if (slot.count <= 0) farlands::ui::craft_cells::clear(slot);
    }
    held_block = static_cast<int>(inventory.get_selected_block());
    std::printf("[v1] double-click: %d of block %d gathered, the hand holds %d\n", moved, id,
                hand_.count);
    std::fflush(stdout);
}

void HudScreens::wheel_move(VoxelEngine::Inventory& inventory, int32_t slot, bool out) {
    const int32_t hotbar = VoxelEngine::Inventory::HOTBAR_SIZE;
    const int32_t id = inv_slot_id(inventory, slot);
    const int32_t count = inv_slot_count(inventory, slot);
    if (out) {
        // Down pushes one item from the hovered slot to the other range.
        if (id <= 0 || count <= 0) return;
        const int32_t moved = inv_zone_add(inventory, id, 1, slot >= hotbar);
        if (moved > 0) {
            inv_store(inventory, slot, count - moved <= 0 ? 0 : id, count - moved);
        }
    } else {
        // Up pulls one item of the same block in from the other range.
        if (id <= 0 || count >= kMaxStack) return;
        const int32_t first = slot >= hotbar ? 0 : hotbar;
        const int32_t last = slot >= hotbar ? hotbar
                                            : hotbar + VoxelEngine::Inventory::INVENTORY_SIZE;
        for (int32_t other = first; other < last; ++other) {
            const int32_t have = inv_slot_count(inventory, other);
            if (inv_slot_id(inventory, other) != id || have <= 0) continue;
            inv_store(inventory, other, have - 1 <= 0 ? 0 : id, have - 1);
            inv_store(inventory, slot, id, count + 1);
            break;
        }
    }
    std::printf("[v1] wheel: slot %d %s, now %d of block %d\n", slot, out ? "out" : "in",
                inv_slot_count(inventory, slot), inv_slot_id(inventory, slot));
    std::fflush(stdout);
}

void HudScreens::wheel_craft(VoxelEngine::Inventory& inventory, int32_t cell, bool out) {
    // The wheel moves one unit between the cell and the inventory zones -- down pushes
    // into the hotbar first then the pack, up pulls the first matching unit out in the
    // same order. The hand is not involved.
    farlands::ui::craft_cells::Stack& slot = craft_[cell];
    if (out) {
        if (slot.count <= 0) return;
        int32_t moved = inv_zone_add(inventory, slot.id, 1, true);
        if (moved == 0) {
            moved = inv_zone_add(inventory, slot.id, 1, false);
        }
        if (moved > 0) {
            --slot.count;
            if (slot.count <= 0) farlands::ui::craft_cells::clear(slot);
            preview_ = craft_preview();
        }
    } else {
        if (slot.id <= 0) return;
        for (int32_t s = 0; s < VoxelEngine::Inventory::HOTBAR_SIZE +
                                   VoxelEngine::Inventory::INVENTORY_SIZE;
             ++s) {
            const int32_t have = inv_slot_count(inventory, s);
            if (inv_slot_id(inventory, s) == slot.id && have > 0) {
                ++slot.count;
                inv_store(inventory, s, have - 1 <= 0 ? 0 : slot.id, have - 1);
                preview_ = craft_preview();
                break;
            }
        }
    }
    std::printf("[v1] wheel: cell %d %s, cell %d\n", cell, out ? "out" : "in", slot.count);
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
