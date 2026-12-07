#include "godot_bindings/inventory.hpp"

#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
namespace inv = VoxelEngine::inventory;

Array Inventory::get_craft_ids() const {
    Array out;
    for (const int32_t id : craft_ids_) {
        out.push_back(id);
    }
    return out;
}

void Inventory::set_craft_ids(const Array& value) {
    for (int32_t i = 0; i < inv::kCraftCells; ++i) {
        craft_ids_[static_cast<size_t>(i)] =
            i < value.size() ? static_cast<int32_t>(value[i]) : 0;
    }
}

Array Inventory::get_craft_counts() const {
    Array out;
    for (const int32_t count : craft_counts_) {
        out.push_back(count);
    }
    return out;
}

void Inventory::set_craft_counts(const Array& value) {
    for (int32_t i = 0; i < inv::kCraftCells; ++i) {
        craft_counts_[static_cast<size_t>(i)] =
            i < value.size() ? static_cast<int32_t>(value[i]) : 0;
    }
}

// Query the recipe book for whatever currently sits in the grid; an unmatched grid, or one
// whose counts no longer cover the ingredients, clears the output preview.
void Inventory::refresh_craft_result() {
    if (player_controller_ == nullptr) {
        craft_result_id_ = 0;
        craft_result_count_ = 0;
        return;
    }
    PackedInt32Array ids;
    PackedInt32Array counts;
    ids.resize(inv::kCraftCells);
    counts.resize(inv::kCraftCells);
    for (int32_t i = 0; i < inv::kCraftCells; ++i) {
        ids[i] = craft_ids_[static_cast<size_t>(i)];
        counts[i] = craft_counts_[static_cast<size_t>(i)];
    }
    const Dictionary result = player_controller_->call("match_recipe", ids, counts);
    if (!result.is_empty() && static_cast<bool>(result.get("ok", false))) {
        craft_result_id_ = static_cast<int32_t>(result.get("block_id", 0));
        craft_result_count_ = static_cast<int32_t>(result.get("count", 0));
    } else {
        craft_result_id_ = 0;
        craft_result_count_ = 0;
    }
}

void Inventory::left_click_craft_input(int32_t cell) {
    if (Input::get_singleton()->is_key_pressed(Key::KEY_SHIFT)) {
        shift_craft_input_to_inventory(cell);
        return;
    }
    int32_t& cell_id = craft_ids_[static_cast<size_t>(cell)];
    int32_t& cell_count = craft_counts_[static_cast<size_t>(cell)];
    if (!is_holding()) {
        // Pick up the whole stack from the cell.
        if (cell_id > 0 && cell_count > 0) {
            held_block_id_ = cell_id;
            held_count_ = cell_count;
            cell_id = 0;
            cell_count = 0;
        }
    } else if (cell_id == 0) {
        cell_id = held_block_id_;
        cell_count = held_count_;
        clear_held();
    } else if (cell_id == held_block_id_) {
        const int32_t merged = held_count_ + cell_count;
        if (merged <= inv::kMaxStack) {
            cell_count = merged;
            clear_held();
        } else {
            cell_count = inv::kMaxStack;
            held_count_ = merged - inv::kMaxStack;
        }
    } else {
        // Different block: swap the two stacks.
        const int32_t previous_id = cell_id;
        const int32_t previous_count = cell_count;
        cell_id = held_block_id_;
        cell_count = held_count_;
        held_block_id_ = previous_id;
        held_count_ = previous_count;
    }
    refresh_craft_result();
    queue_redraw();
}

void Inventory::right_click_craft_input(int32_t cell) {
    int32_t& cell_id = craft_ids_[static_cast<size_t>(cell)];
    int32_t& cell_count = craft_counts_[static_cast<size_t>(cell)];
    if (!is_holding()) {
        // Pick up half the stack (rounded up), leave the rest.
        if (cell_id > 0 && cell_count > 0) {
            const int32_t pick = static_cast<int32_t>((cell_count + 1) / 2.0);
            held_block_id_ = cell_id;
            held_count_ = pick;
            const int32_t rest = cell_count - pick;
            cell_count = rest;
            if (rest <= 0) {
                cell_id = 0;
            }
        }
    } else {
        craft_place_one(cell);
    }
    refresh_craft_result();
    queue_redraw();
}

// The mirror of handle_drag_action for the crafting cells.
void Inventory::handle_craft_drag_action(int32_t cell) {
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

bool Inventory::craft_place_one(int32_t cell) {
    if (!is_holding()) {
        return false;
    }
    int32_t& cell_id = craft_ids_[static_cast<size_t>(cell)];
    int32_t& cell_count = craft_counts_[static_cast<size_t>(cell)];
    if (cell_id == 0) {
        cell_id = held_block_id_;
        cell_count = 1;
        held_count_ -= 1;
    } else if (cell_id == held_block_id_ && cell_count < inv::kMaxStack) {
        cell_count += 1;
        held_count_ -= 1;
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

void Inventory::craft_collect_from_cell(int32_t cell) {
    if (!is_holding()) {
        return;
    }
    int32_t& cell_id = craft_ids_[static_cast<size_t>(cell)];
    int32_t& cell_count = craft_counts_[static_cast<size_t>(cell)];
    if (cell_id == held_block_id_ && cell_count > 0) {
        const int32_t space_left = inv::kMaxStack - held_count_;
        if (space_left > 0) {
            const int32_t take = std::min(cell_count, space_left);
            held_count_ += take;
            cell_count -= take;
            if (cell_count <= 0) {
                cell_id = 0;
            }
            refresh_craft_result();
            queue_redraw();
        }
    }
}

// Wheel over a crafting cell pushes/pulls 1 unit between it and the inventory zones (hotbar
// first, then main), matching the slot behaviour.
void Inventory::handle_craft_scroll_transfer(int32_t cell, const Ref<InputEvent>& event) {
    const InputEventMouseButton* const button =
        Object::cast_to<InputEventMouseButton>(event.ptr());
    if (button == nullptr) {
        return;
    }
    int32_t& cell_id = craft_ids_[static_cast<size_t>(cell)];
    int32_t& cell_count = craft_counts_[static_cast<size_t>(cell)];
    if (button->get_button_index() == MouseButton::MOUSE_BUTTON_WHEEL_DOWN) {
        if (cell_id > 0 && cell_count > 0) {
            int32_t moved = quick_transfer_to_zone(cell_id, 1, true);
            if (moved == 0) {
                moved = quick_transfer_to_zone(cell_id, 1, false);
            }
            if (moved > 0) {
                cell_count -= 1;
                if (cell_count <= 0) {
                    cell_id = 0;
                }
                refresh_craft_result();
                queue_redraw();
            }
        }
        return;
    }
    if (button->get_button_index() != MouseButton::MOUSE_BUTTON_WHEEL_UP || cell_id <= 0) {
        return;
    }
    // Pull 1 matching unit out of the inventory into the cell.
    const int32_t zones[2][2] = {{inv::kHotbarSize, 0}, {inv::kInventorySize, inv::kHotbarSize}};
    for (const auto& zone : zones) {
        for (int32_t i = 0; i < zone[0]; ++i) {
            const int32_t slot = zone[1] + i;
            if (slot_block_id(slot) == cell_id && slot_count(slot) > 0) {
                cell_count += 1;
                set_slot(slot, cell_id, slot_count(slot) - 1);
                refresh_craft_result();
                queue_redraw();
                return;
            }
        }
    }
}

// Shift-click a grid cell: return its stack to the inventory (hotbar first, then main);
// anything that does not fit stays in the grid.
void Inventory::shift_craft_input_to_inventory(int32_t cell) {
    int32_t& cell_id = craft_ids_[static_cast<size_t>(cell)];
    int32_t& cell_count = craft_counts_[static_cast<size_t>(cell)];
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
            cell_id = 0;
            cell_count = 0;
        } else {
            cell_count = remaining;
        }
    }
    refresh_craft_result();
    queue_redraw();
}

// Craft once (or repeatedly while possible on shift-click). Stops when the grid runs out of
// ingredients or the cursor cannot fit another result.
void Inventory::take_craft_output(bool craft_all) {
    const std::array<int32_t, inv::kCraftCells> before_ids = craft_ids_;
    const std::array<int32_t, inv::kCraftCells> before_counts = craft_counts_;
    const int32_t before_output = craft_result_id_;
    while (craft_result_id_ > 0 && craft_result_count_ > 0) {
        if (is_holding() && (held_block_id_ != craft_result_id_ ||
                             held_count_ + craft_result_count_ > inv::kMaxStack)) {
            break;
        }
        if (player_controller_ == nullptr) {
            break;
        }
        PackedInt32Array ids;
        PackedInt32Array counts;
        ids.resize(inv::kCraftCells);
        counts.resize(inv::kCraftCells);
        for (int32_t i = 0; i < inv::kCraftCells; ++i) {
            ids[i] = craft_ids_[static_cast<size_t>(i)];
            counts[i] = craft_counts_[static_cast<size_t>(i)];
        }
        const Dictionary result = player_controller_->call("craft_recipe", ids, counts);
        if (result.is_empty() || !static_cast<bool>(result.get("ok", false))) {
            break;
        }
        const Array new_counts = result.get("new_counts", Array());
        for (int32_t i = 0; i < inv::kCraftCells; ++i) {
            const int32_t next = i < new_counts.size() ? static_cast<int32_t>(new_counts[i]) : 0;
            craft_counts_[static_cast<size_t>(i)] = next;
            if (next <= 0) {
                craft_ids_[static_cast<size_t>(i)] = 0; // a drained cell has no stale id
            }
        }
        if (is_holding()) {
            held_count_ += craft_result_count_;
        } else {
            held_block_id_ = craft_result_id_;
            held_count_ = craft_result_count_;
        }
        // Re-evaluate the preview against the deducted grid before looping.
        refresh_craft_result();
        if (!craft_all) {
            break;
        }
    }
    queue_redraw();
    // What the craft spent comes apart where it was drawn: the cells it drained, and the
    // preview itself once the recipe is no longer possible.
    for (int32_t i = 0; i < inv::kCraftCells; ++i) {
        if (before_counts[static_cast<size_t>(i)] > 0 &&
            craft_counts_[static_cast<size_t>(i)] <= 0) {
            spend_craft_cell(i, before_ids[static_cast<size_t>(i)]);
        }
    }
    if (before_output > 0 && craft_result_id_ == 0) {
        spend_craft_cell(inv::kCraftOutput, before_output);
    }
}
