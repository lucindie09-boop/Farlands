// `--shift-demo`: one shift-click and one shift-drag through the pack's own rule, printed.
// This used to be `Hud::shift_demo`, a member that existed only for the flag; as a probe it
// is a free function that drives the same public `Hud::shift_move` the pointer path calls,
// so the HUD keeps no demo state.

#include "src/client/probes/probes.hpp"

#include "core/block_table.hpp"
#include "src/client/app/vk_hud.hpp"

#include "core/block_types.hpp"
#include "ui/inventory_layout.hpp"
#include "ui/inventory_quick_move.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

namespace quick_move = farlands::ui::quick_move;
namespace layout = farlands::ui::inventory_layout;

// A slot's stack in the screen's order: 0..8 is the bar, the rest is the pack. The same
// reading `vk_hud_shift.cpp`'s file-local `stack_in` does; the demo cannot share it because
// it is anonymous-namespace state of a file this probe does not link against.
[[nodiscard]] quick_move::Stack stack_in(const VoxelEngine::Inventory& inventory, int32_t slot) {
    const bool hotbar = slot < VoxelEngine::Inventory::HOTBAR_SIZE;
    const VoxelEngine::InventorySlot& item =
        hotbar ? inventory.get_hotbar_slot(slot)
               : inventory.get_inventory_slot(slot - VoxelEngine::Inventory::HOTBAR_SIZE);
    if (item.is_empty()) return quick_move::Stack{};
    return quick_move::Stack{static_cast<int32_t>(item.block_id), item.count};
}

} // namespace

int run_shift_demo() {
    // The block table first: a stack's name comes out of the registry, and it is empty
    // until the table is read.
    VoxelEngine::load_block_table();
    VoxelEngine::Inventory inventory;
    Hud::seed(inventory);
    int32_t held_block = VoxelEngine::BlockIDs::STONE;
    Hud hud;

    // The two gestures, without a mouse: one shift-click on the first filled slot, then a
    // drag across the three slots after it, in the order the pointer would cross them.
    int32_t from = -1;
    for (int32_t slot = 0; slot < layout::kTotalSlots && from < 0; ++slot) {
        if (stack_in(inventory, slot).count > 0) from = slot;
    }
    if (from < 0) {
        std::printf("[v1] shift-demo: every slot is empty, so there is nothing to move\n");
        std::fflush(stdout);
        return 0;
    }
    hud.shift_move(inventory, from, held_block);
    int32_t crossed = 0;
    for (int32_t i = 1; i <= 3; ++i) {
        const int32_t slot = (from + i) % layout::kTotalSlots;
        if (hud.shift_move(inventory, slot, held_block) > 0) ++crossed;
    }
    std::printf("[v1] shift-drag: %d slot(s)\n", crossed);
    std::fflush(stdout);
    return 0;
}

} // namespace detail
} // namespace vk1
