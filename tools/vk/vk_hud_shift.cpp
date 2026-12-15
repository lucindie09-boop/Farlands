// Shift on the inventory screen: the whole stack moves to the other range. The rule is
// `ui/inventory_quick_move.hpp`; this file is the screen's half of it -- the reading of the
// 36 slots and the four crafting cells, the writes back, and the line a run prints.
//
// Split from `vk_hud_inventory.cpp`, which draws the screen and owns the plain click: this
// is the modifier's path, and the game keeps the two apart for the same reason
// (`Inventory::quick_transfer_slot` against `left_click_slot`).

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_hud_internal.hpp"

#include "core/block_types.hpp"
#include "ui/inventory_layout.hpp"
#include "ui/inventory_quick_move.hpp"

#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {

using hud_detail::kMaxStack;

namespace {

namespace quick_move = farlands::ui::quick_move;
namespace layout = farlands::ui::inventory_layout;

// A slot's stack in the screen's order: 0..8 is the bar, the rest is the pack.
[[nodiscard]] quick_move::Stack stack_in(const VoxelEngine::Inventory& inventory, int32_t slot) {
    const bool hotbar = slot < VoxelEngine::Inventory::HOTBAR_SIZE;
    const VoxelEngine::InventorySlot& item =
        hotbar ? inventory.get_hotbar_slot(slot)
               : inventory.get_inventory_slot(slot - VoxelEngine::Inventory::HOTBAR_SIZE);
    if (item.is_empty()) return quick_move::Stack{};
    return quick_move::Stack{static_cast<int32_t>(item.block_id), item.count};
}

void write_slot(VoxelEngine::Inventory& inventory, int32_t slot, int32_t id, int32_t count) {
    const auto block = static_cast<VoxelEngine::BlockID>(id > 0 ? id : 0);
    if (slot < VoxelEngine::Inventory::HOTBAR_SIZE) {
        inventory.set_hotbar_slot(slot, block, count);
    } else {
        inventory.set_inventory_slot(slot - VoxelEngine::Inventory::HOTBAR_SIZE, block, count);
    }
}

// The block's own name, out of the registry the game reads. A block with no name in the data
// reads as "unnamed", so a run's line never prints an empty word.
[[nodiscard]] const char* block_name(int32_t id) {
    if (id <= 0) return "nothing";
    const VoxelEngine::BlockType& block = VoxelEngine::BlockRegistry::get_instance().get_block(
        static_cast<VoxelEngine::BlockID>(id));
    return block.name != nullptr ? block.name : "unnamed";
}

} // namespace

void Hud::apply_shift_plan(VoxelEngine::Inventory& inventory,
                           const quick_move::Plan& plan) {
    for (int32_t i = 0; i < plan.count; ++i) {
        write_slot(inventory, plan.writes[i].slot, plan.writes[i].id, plan.writes[i].count);
    }
}

int32_t Hud::shift_move(VoxelEngine::Inventory& inventory, int32_t slot, int& held_block) {
    if (slot < 0 || slot >= layout::kTotalSlots) return 0;
    const quick_move::Stack before = stack_in(inventory, slot);
    if (before.id <= 0 || before.count <= 0) return 0;
    // The source slot is in the other range, so no write from `fill` lands on it: the plan's
    // last write is the source's own remainder.
    const quick_move::Plan plan =
        quick_move::transfer_stack(slot, kMaxStack, [&inventory](int32_t at) {
            return stack_in(inventory, at);
        });
    if (plan.moved <= 0) return 0;
    apply_shift_plan(inventory, plan);
    // The bar's contents changed, so the block the editor would place is read again.
    held_block = static_cast<int>(inventory.get_selected_block());
    const int32_t left = before.count - plan.moved;
    std::printf("[v1] shift-move: %s x%d slot %d -> %s, %d left\n", block_name(before.id),
                plan.moved, slot,
                quick_move::range_of(slot) == quick_move::Range::kHotbar ? "pack" : "hotbar",
                left);
    std::fflush(stdout);
    return plan.moved;
}

int32_t Hud::shift_craft_to_pack(VoxelEngine::Inventory& inventory, int32_t cell) {
    if (cell < 0 || cell >= layout::kCraftCells) return 0;
    farlands::ui::craft_cells::Stack& stack = craft_[static_cast<size_t>(cell)];
    if (!farlands::ui::craft_cells::holding(stack)) return 0;
    const int32_t id = stack.id;
    // The game's order is the hotbar zone first, then the pack -- `craft_stack_plan` is the
    // same two fills the table's cells use.
    const quick_move::Plan plan = hud_detail::craft_stack_plan(inventory, stack.id, stack.count);
    if (plan.moved <= 0) return 0;
    apply_shift_plan(inventory, plan);
    const int32_t left = stack.count - plan.moved;
    stack.count = left;
    if (left <= 0) farlands::ui::craft_cells::clear(stack);
    std::printf("[v1] shift-move: %s x%d craft %d -> inventory, %d left\n", block_name(id),
                plan.moved, cell, left);
    std::fflush(stdout);
    return plan.moved;
}

int32_t Hud::shift_craft_all() {
    // The game's `take_craft_output(craft_all)`: the output is taken again and again while
    // the grid still makes a result and the cursor has room for it.
    int32_t made = 0;
    while (take_output()) {
        ++made;
    }
    if (made > 0) {
        std::printf("[v1] shift-craft: %d result(s) into the hand\n", made);
        std::fflush(stdout);
    }
    return made;
}

void Hud::shift_demo(VoxelEngine::Inventory& inventory, int& held_block) {
    // The two gestures, without a mouse: one shift-click on the first filled slot, then a
    // drag across the three slots after it, in the order the pointer would cross them.
    int32_t from = -1;
    for (int32_t slot = 0; slot < layout::kTotalSlots && from < 0; ++slot) {
        if (stack_in(inventory, slot).count > 0) from = slot;
    }
    if (from < 0) {
        std::printf("[v1] shift-demo: every slot is empty, so there is nothing to move\n");
        std::fflush(stdout);
        return;
    }
    shift_move(inventory, from, held_block);
    int32_t crossed = 0;
    for (int32_t i = 1; i <= 3; ++i) {
        const int32_t slot = (from + i) % layout::kTotalSlots;
        if (shift_move(inventory, slot, held_block) > 0) ++crossed;
    }
    std::printf("[v1] shift-drag: %d slot(s)\n", crossed);
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
