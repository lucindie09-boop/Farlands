// The native crafting table's 3x3 grid: the recipe preview, the click-to-hold rules
// inside the cells, drag-painting and collecting across them, the wheel's one-unit
// transfers, shift-returning a cell to the inventory, and taking the output (once, or
// repeatedly on a shift-click). Moved one-for-one from
// scripts/crafting_table_menu.gd.

#include "godot_bindings/crafting_table_menu.hpp"

#include "godot_bindings/player_controller.hpp"

#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>

#include <algorithm>

using namespace godot;

void CraftingTableMenu::refresh_craft_result() {
    // Ask the C++ RecipeBook what the grid currently makes; an unmatched grid, or one
    // whose counts no longer cover the ingredients, clears the preview.
    if (player_native_ == nullptr) {
        craft_result_id_ = 0;
        craft_result_count_ = 0;
        return;
    }
    const Dictionary res = player_native_->match_recipe(craft_id_grid(), craft_count_grid());
    if (!res.is_empty() && static_cast<bool>(res.get("ok", false))) {
        craft_result_id_ = static_cast<int32_t>(res.get("block_id", 0));
        craft_result_count_ = static_cast<int32_t>(res.get("count", 0));
    } else {
        craft_result_id_ = 0;
        craft_result_count_ = 0;
    }
}

void CraftingTableMenu::left_click_craft_input(int32_t cell) {
    if (Input::get_singleton()->is_key_pressed(Key::KEY_SHIFT)) {
        shift_craft_input_to_inventory(cell);
        return;
    }
    const size_t at = static_cast<size_t>(cell);
    const int32_t cell_id = craft_ids_[at];
    const int32_t cell_count = craft_counts_[at];
    if (!is_holding()) {
        if (cell_id > 0 && cell_count > 0) {
            held_block_id_ = cell_id;
            held_count_ = cell_count;
            craft_ids_[at] = 0;
            craft_counts_[at] = 0;
        }
    } else if (cell_id == 0) {
        craft_ids_[at] = held_block_id_;
        craft_counts_[at] = held_count_;
        clear_held();
    } else if (cell_id == held_block_id_) {
        const int32_t merged = held_count_ + cell_count;
        if (merged <= kMaxStack) {
            craft_counts_[at] = merged;
            clear_held();
        } else {
            craft_counts_[at] = kMaxStack;
            held_count_ = merged - kMaxStack;
        }
    } else {
        craft_ids_[at] = held_block_id_;
        craft_counts_[at] = held_count_;
        held_block_id_ = cell_id;
        held_count_ = cell_count;
    }
    refresh_craft_result();
    queue_redraw();
}

void CraftingTableMenu::right_click_craft_input(int32_t cell) {
    const size_t at = static_cast<size_t>(cell);
    const int32_t cell_id = craft_ids_[at];
    const int32_t cell_count = craft_counts_[at];
    if (!is_holding()) {
        if (cell_id > 0 && cell_count > 0) {
            const int32_t pick = static_cast<int32_t>((cell_count + 1) / 2.0);
            held_block_id_ = cell_id;
            held_count_ = pick;
            const int32_t rest = cell_count - pick;
            craft_counts_[at] = rest;
            if (rest <= 0) {
                craft_ids_[at] = 0;
            }
        }
    } else {
        craft_place_one(cell);
    }
    refresh_craft_result();
    queue_redraw();
}

void CraftingTableMenu::handle_craft_drag_action(int32_t cell) {
    if (drag_button_ == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_RIGHT) && is_holding()) {
        craft_place_one(cell);
    } else if (drag_button_ == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_LEFT) &&
               drag_shift_) {
        shift_craft_input_to_inventory(cell);
    } else if (drag_button_ == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_LEFT) &&
               is_holding()) {
        craft_collect_from_cell(cell);
    }
}

bool CraftingTableMenu::craft_place_one(int32_t cell) {
    if (!is_holding()) {
        return false;
    }
    const size_t at = static_cast<size_t>(cell);
    const int32_t cell_id = craft_ids_[at];
    const int32_t cell_count = craft_counts_[at];
    if (cell_id == 0) {
        craft_ids_[at] = held_block_id_;
        craft_counts_[at] = 1;
        --held_count_;
    } else if (cell_id == held_block_id_ && cell_count < kMaxStack) {
        craft_counts_[at] = cell_count + 1;
        --held_count_;
    } else {
        return false;
    }
    if (held_count_ <= 0) {
        clear_held();
    }
    refresh_craft_result();
    queue_redraw();
    return true;
}

void CraftingTableMenu::craft_collect_from_cell(int32_t cell) {
    if (!is_holding()) {
        return;
    }
    const size_t at = static_cast<size_t>(cell);
    if (craft_ids_[at] == held_block_id_ && craft_counts_[at] > 0) {
        const int32_t space_left = kMaxStack - held_count_;
        if (space_left > 0) {
            const int32_t take = std::min(craft_counts_[at], space_left);
            held_count_ += take;
            craft_counts_[at] -= take;
            if (craft_counts_[at] <= 0) {
                craft_ids_[at] = 0;
            }
            refresh_craft_result();
            queue_redraw();
        }
    }
}

void CraftingTableMenu::handle_craft_scroll_transfer(int32_t cell,
                                                     const Ref<InputEvent>& event) {
    const Ref<InputEventMouseButton> button = event;
    if (button.is_null()) {
        return;
    }
    const size_t at = static_cast<size_t>(cell);
    const int32_t cell_id = craft_ids_[at];

    if (button->get_button_index() == MouseButton::MOUSE_BUTTON_WHEEL_DOWN) {
        // Push one unit out of the cell into the inventory, hotbar first.
        if (cell_id > 0 && craft_counts_[at] > 0) {
            int32_t moved = quick_transfer_to_zone(cell_id, 1, true);
            if (moved == 0) {
                moved = quick_transfer_to_zone(cell_id, 1, false);
            }
            if (moved > 0) {
                --craft_counts_[at];
                if (craft_counts_[at] <= 0) {
                    craft_ids_[at] = 0;
                }
                refresh_craft_result();
                queue_redraw();
            }
        }
        return;
    }

    // Up pulls one matching unit out of the inventory into the cell.
    if (button->get_button_index() != MouseButton::MOUSE_BUTTON_WHEEL_UP || cell_id <= 0) {
        return;
    }
    const int32_t zones[2][2] = {{kHotbarSize, 0}, {kInventorySize, kHotbarSize}};
    for (const auto& zone : zones) {
        for (int32_t i = 0; i < zone[0]; ++i) {
            const int32_t s = zone[1] + i;
            if (slot_block_id(s) == cell_id && slot_count(s) > 0) {
                ++craft_counts_[at];
                write_slot(s, cell_id, slot_count(s) - 1);
                refresh_craft_result();
                queue_redraw();
                return;
            }
        }
    }
}

void CraftingTableMenu::shift_craft_input_to_inventory(int32_t cell) {
    // Shift-click a grid cell: return its stack to the inventory (hotbar first, then the
    // main grid); whatever does not fit stays in the cell.
    const size_t at = static_cast<size_t>(cell);
    const int32_t cell_id = craft_ids_[at];
    const int32_t cell_count = craft_counts_[at];
    if (cell_id == 0 || cell_count == 0) {
        return;
    }
    int32_t moved = quick_transfer_to_zone(cell_id, cell_count, true);
    if (moved < cell_count) {
        moved += quick_transfer_to_zone(cell_id, cell_count - moved, false);
    }
    if (moved > 0) {
        const int32_t remaining = cell_count - moved;
        if (remaining <= 0) {
            craft_ids_[at] = 0;
            craft_counts_[at] = 0;
        } else {
            craft_counts_[at] = remaining;
        }
    }
    refresh_craft_result();
    queue_redraw();
}

void CraftingTableMenu::take_craft_output(bool craft_all) {
    // Craft once, or repeatedly on a shift-click. Stops when the grid runs out of
    // ingredients or the cursor cannot fit another result.
    const std::array<int32_t, 9> before_ids = craft_ids_;
    const std::array<int32_t, 9> before_counts = craft_counts_;
    const int32_t before_output = craft_result_id_;

    while (craft_result_id_ > 0 && craft_result_count_ > 0) {
        if (is_holding() && (held_block_id_ != craft_result_id_ ||
                             held_count_ + craft_result_count_ > kMaxStack)) {
            break;
        }
        if (player_native_ == nullptr) {
            break;
        }
        const Dictionary res =
            player_native_->craft_recipe(craft_id_grid(), craft_count_grid());
        if (res.is_empty() || !static_cast<bool>(res.get("ok", false))) {
            break;
        }
        const PackedInt32Array new_counts =
            res.get("new_counts", PackedInt32Array());
        for (int32_t i = 0; i < kCraftCells; ++i) {
            const size_t at = static_cast<size_t>(i);
            craft_counts_[at] = i < new_counts.size() ? new_counts[i] : 0;
            if (craft_counts_[at] <= 0) {
                // A drained cell has to lose its stale id, or the next match sees it.
                craft_ids_[at] = 0;
            }
        }
        if (is_holding()) {
            held_count_ += craft_result_count_;
        } else {
            held_block_id_ = craft_result_id_;
            held_count_ = craft_result_count_;
        }
        // Re-evaluate against the deducted grid before the next round.
        refresh_craft_result();
        if (!craft_all) {
            break;
        }
    }
    queue_redraw();

    // What the craft spent comes apart where it was drawn: the cells it drained, and the
    // preview itself once the recipe is no longer possible.
    for (int32_t i = 0; i < kCraftCells; ++i) {
        const size_t at = static_cast<size_t>(i);
        if (before_counts[at] > 0 && craft_counts_[at] <= 0) {
            spend_craft_cell(i, before_ids[at]);
        }
    }
    if (before_output > 0 && craft_result_id_ == 0) {
        spend_craft_cell(kCraftCells, before_output);
    }
}
