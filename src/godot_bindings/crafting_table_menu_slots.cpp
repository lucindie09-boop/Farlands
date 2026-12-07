// The native crafting table's container behaviour: click-to-hold, drag placement and
// collection, shift quick-transfer between the hotbar and the main grid, the scroll
// wheel's one-unit transfers, double-click gathering, and the 3x3 grid's own matching,
// placing and crafting. Moved one-for-one from scripts/crafting_table_menu.gd.

#include "godot_bindings/crafting_table_menu.hpp"

#include "godot_bindings/player_controller.hpp"

#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>

#include <algorithm>

using namespace godot;

namespace {

// The held stack is the inventory's own size; the grid and the inventory agree on it.

} // namespace

int32_t CraftingTableMenu::slot_block_id(int32_t slot) const {
    if (player_native_ == nullptr) {
        return 0;
    }
    if (slot < kHotbarSize) {
        return player_native_->get_hotbar_slot_block_id(slot);
    }
    return player_native_->get_inventory_slot_block_id(slot - kHotbarSize);
}

int32_t CraftingTableMenu::slot_count(int32_t slot) const {
    if (player_native_ == nullptr) {
        return 0;
    }
    if (slot < kHotbarSize) {
        return player_native_->get_hotbar_slot_count(slot);
    }
    return player_native_->get_inventory_slot_count(slot - kHotbarSize);
}

void CraftingTableMenu::write_slot(int32_t slot, int32_t block_id, int32_t count) {
    if (player_native_ == nullptr) {
        return;
    }
    if (slot < kHotbarSize) {
        player_native_->set_hotbar_slot(slot, block_id, count);
    } else {
        player_native_->set_inventory_slot(slot - kHotbarSize, block_id, count);
    }
}

void CraftingTableMenu::clear_held() {
    held_block_id_ = 0;
    held_count_ = 0;
}

void CraftingTableMenu::_gui_input(const Ref<InputEvent>& event) {
    if (!is_open_ || event.is_null()) {
        return;
    }

    const Ref<InputEventMouseMotion> motion = event;
    if (motion.is_valid()) {
        const int32_t cslot = craft_slot_at_position(motion->get_position());
        if (cslot != hovered_craft_) {
            hovered_craft_ = cslot;
            queue_redraw();
        }
        const int32_t slot = slot_at_position(motion->get_position());
        if (slot != hovered_slot_) {
            hovered_slot_ = slot;
            queue_redraw();
        }

        // A drag action fires on entering a slot, never on leaving to the background.
        if (drag_button_ >= 0 && slot != drag_last_slot_) {
            if (slot >= 0) {
                handle_drag_action(slot);
            }
            drag_last_slot_ = slot;
        }

        // The crafting cells are tracked separately, so one drag can cross both zones
        // without re-firing a cell it has already passed through.
        if (drag_button_ >= 0) {
            if (cslot >= 0 && cslot != drag_last_craft_) {
                if (cslot < kCraftCells) { // no drag actions on the output cell
                    handle_craft_drag_action(cslot);
                    drag_last_craft_ = cslot;
                }
            } else if (cslot < 0) {
                drag_last_craft_ = -1;
            }
        }
        return;
    }

    const Ref<InputEventMouseButton> button = event;
    if (button.is_null()) {
        return;
    }
    const int32_t slot = slot_at_position(button->get_position());
    const int32_t cslot = craft_slot_at_position(button->get_position());
    const MouseButton index = button->get_button_index();
    const bool is_left = index == MouseButton::MOUSE_BUTTON_LEFT;
    const bool is_right = index == MouseButton::MOUSE_BUTTON_RIGHT;
    const bool is_wheel = index == MouseButton::MOUSE_BUTTON_WHEEL_UP ||
                          index == MouseButton::MOUSE_BUTTON_WHEEL_DOWN;

    if (!button->is_pressed()) {
        // A release ALWAYS clears the drag, wherever it lands: swallowing releases over
        // the crafting area left drags stuck on.
        if (static_cast<int32_t>(index) == drag_button_) {
            drag_button_ = -1;
            drag_shift_ = false;
            drag_last_slot_ = -1;
            drag_last_craft_ = -1;
        }
        return;
    }

    // The crafting area takes precedence (the two never overlap).
    if (cslot >= 0) {
        if (cslot == kOutCell) {
            if (is_left || is_right) {
                take_craft_output(is_left &&
                                  Input::get_singleton()->is_key_pressed(Key::KEY_SHIFT));
            }
        } else if (is_left) {
            left_click_craft_input(cslot);
            drag_button_ = static_cast<int32_t>(MouseButton::MOUSE_BUTTON_LEFT);
            drag_shift_ = Input::get_singleton()->is_key_pressed(Key::KEY_SHIFT);
            drag_last_craft_ = cslot;
        } else if (is_right) {
            right_click_craft_input(cslot);
            drag_button_ = static_cast<int32_t>(MouseButton::MOUSE_BUTTON_RIGHT);
            drag_shift_ = Input::get_singleton()->is_key_pressed(Key::KEY_SHIFT);
            drag_last_craft_ = cslot;
        } else if (is_wheel) {
            handle_craft_scroll_transfer(cslot, event);
        }
        return; // no double-click gather over the crafting area
    }

    if (is_wheel) {
        if (slot >= 0) {
            handle_scroll_transfer(slot, event);
        }
        return; // a wheel event is never a drag button
    }

    if (slot < 0) {
        return;
    }
    // Double-click gather: the second press of a double click collects every matching
    // stack instead of running the normal click.
    if (is_left && button->is_double_click() && is_holding()) {
        collect_all_matching();
        return;
    }
    drag_button_ = static_cast<int32_t>(index);
    drag_shift_ = Input::get_singleton()->is_key_pressed(Key::KEY_SHIFT);
    drag_last_slot_ = slot;
    if (is_left) {
        left_click_slot(slot);
    } else if (is_right) {
        right_click_slot(slot);
    }
}

void CraftingTableMenu::left_click_slot(int32_t slot) {
    selected_slot_ = slot;
    if (slot < kHotbarSize && player_native_ != nullptr) {
        player_native_->select_hotbar_slot(slot);
    }

    if (Input::get_singleton()->is_key_pressed(Key::KEY_SHIFT)) {
        quick_transfer_slot(slot);
        return;
    }

    const int32_t slot_id = slot_block_id(slot);
    const int32_t slot_count_here = slot_count(slot);

    if (!is_holding()) {
        // Pick the whole stack up.
        if (slot_id > 0 && slot_count_here > 0) {
            held_block_id_ = slot_id;
            held_count_ = slot_count_here;
            write_slot(slot, 0, 0);
        }
    } else if (slot_id == 0) {
        // Empty slot: the entire held stack goes down.
        write_slot(slot, held_block_id_, held_count_);
        clear_held();
    } else if (slot_id == held_block_id_) {
        // Same block: merge up to a full stack, the overflow stays in hand.
        const int32_t merged = held_count_ + slot_count_here;
        if (merged <= kMaxStack) {
            write_slot(slot, held_block_id_, merged);
            clear_held();
        } else {
            write_slot(slot, held_block_id_, kMaxStack);
            held_count_ = merged - kMaxStack;
        }
    } else {
        // Different block: swap the two stacks.
        write_slot(slot, held_block_id_, held_count_);
        held_block_id_ = slot_id;
        held_count_ = slot_count_here;
    }
    queue_redraw();
}

void CraftingTableMenu::right_click_slot(int32_t slot) {
    const int32_t slot_id = slot_block_id(slot);
    const int32_t slot_count_here = slot_count(slot);

    if (!is_holding()) {
        // Pick up half the stack, rounded up, and leave the rest.
        if (slot_id > 0 && slot_count_here > 0) {
            const int32_t pick = static_cast<int32_t>((slot_count_here + 1) / 2.0);
            held_block_id_ = slot_id;
            held_count_ = pick;
            const int32_t rest = slot_count_here - pick;
            write_slot(slot, rest <= 0 ? 0 : slot_id, rest <= 0 ? 0 : rest);
        }
    } else {
        try_place_one(slot);
    }
    queue_redraw();
}

void CraftingTableMenu::handle_drag_action(int32_t slot) {
    // Shift has highest priority: an explicit modifier beats every hold-based behaviour.
    if (drag_button_ == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_LEFT) && drag_shift_) {
        quick_transfer_slot(slot);
    } else if (drag_button_ == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_RIGHT) &&
               is_holding()) {
        try_place_one(slot);
    } else if (drag_button_ == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_LEFT) &&
               is_holding()) {
        try_collect_from_slot(slot);
    }
}

bool CraftingTableMenu::try_place_one(int32_t slot) {
    if (!is_holding()) {
        return false;
    }
    const int32_t slot_id = slot_block_id(slot);
    const int32_t slot_count_here = slot_count(slot);
    if (slot_id == 0) {
        write_slot(slot, held_block_id_, 1);
        --held_count_;
    } else if (slot_id == held_block_id_ && slot_count_here < kMaxStack) {
        write_slot(slot, slot_id, slot_count_here + 1);
        --held_count_;
    } else {
        return false; // incompatible or full
    }
    if (held_count_ <= 0) {
        clear_held();
    }
    queue_redraw();
    return true;
}

void CraftingTableMenu::try_collect_from_slot(int32_t slot) {
    if (!is_holding()) {
        return;
    }
    const int32_t slot_id = slot_block_id(slot);
    const int32_t slot_count_here = slot_count(slot);
    if (slot_id == held_block_id_ && slot_count_here > 0) {
        const int32_t space_left = kMaxStack - held_count_;
        if (space_left > 0) {
            const int32_t take = std::min(slot_count_here, space_left);
            held_count_ += take;
            write_slot(slot, slot_id, slot_count_here - take);
            queue_redraw();
        }
    }
}

void CraftingTableMenu::quick_transfer_slot(int32_t slot) {
    const int32_t slot_id = slot_block_id(slot);
    const int32_t slot_count_here = slot_count(slot);
    if (slot_id == 0 || slot_count_here == 0) {
        return;
    }
    const bool source_is_hotbar = is_hotbar_slot(slot);
    const int32_t moved =
        quick_transfer_to_zone(slot_id, slot_count_here, !source_is_hotbar);
    if (moved > 0) {
        const int32_t remaining = slot_count_here - moved;
        write_slot(slot, remaining <= 0 ? 0 : slot_id, remaining <= 0 ? 0 : remaining);
        queue_redraw();
    }
}

int32_t CraftingTableMenu::quick_transfer_to_zone(int32_t block_id, int32_t count,
                                                  bool target_is_hotbar) {
    int32_t moved = 0;
    int32_t remaining = count;
    const int32_t zone_size = target_is_hotbar ? kHotbarSize : kInventorySize;
    const int32_t zone_offset = target_is_hotbar ? 0 : kHotbarSize;

    // First fill the target zone's existing same-block stacks...
    for (int32_t i = 0; i < zone_size && remaining > 0; ++i) {
        const int32_t slot_index = zone_offset + i;
        const int32_t slot_id = slot_block_id(slot_index);
        const int32_t slot_count_here = slot_count(slot_index);
        if (slot_id == block_id && slot_count_here < kMaxStack) {
            const int32_t add = std::min(remaining, kMaxStack - slot_count_here);
            write_slot(slot_index, block_id, slot_count_here + add);
            moved += add;
            remaining -= add;
        }
    }

    // ...then put what is left in the first empty slot, and only one of them.
    if (remaining > 0) {
        for (int32_t i = 0; i < zone_size && remaining > 0; ++i) {
            const int32_t slot_index = zone_offset + i;
            if (slot_block_id(slot_index) == 0) {
                const int32_t add = std::min(remaining, kMaxStack);
                write_slot(slot_index, block_id, add);
                moved += add;
                remaining -= add;
                break;
            }
        }
    }
    return moved;
}

void CraftingTableMenu::handle_scroll_transfer(int32_t slot, const Ref<InputEvent>& event) {
    const Ref<InputEventMouseButton> button = event;
    if (button.is_null()) {
        return;
    }
    const int32_t slot_id = slot_block_id(slot);
    const int32_t slot_count_here = slot_count(slot);

    if (button->get_button_index() == MouseButton::MOUSE_BUTTON_WHEEL_DOWN) {
        // Down pushes one unit from the hovered slot into the other zone.
        if (slot_id > 0 && slot_count_here > 0) {
            const bool is_source_hotbar = is_hotbar_slot(slot);
            const int32_t moved = quick_transfer_to_zone(slot_id, 1, !is_source_hotbar);
            if (moved > 0) {
                const int32_t remaining = slot_count_here - moved;
                write_slot(slot, remaining <= 0 ? 0 : slot_id, remaining <= 0 ? 0 : remaining);
                queue_redraw();
            }
        }
        return;
    }

    // Up pulls one unit of the same block out of the other zone.
    if (button->get_button_index() != MouseButton::MOUSE_BUTTON_WHEEL_UP || slot_id <= 0) {
        return;
    }
    const bool is_source_hotbar = is_hotbar_slot(slot);
    const bool target_is_hotbar = !is_source_hotbar;
    const int32_t zone_size = target_is_hotbar ? kHotbarSize : kInventorySize;
    const int32_t zone_offset = target_is_hotbar ? 0 : kHotbarSize;
    for (int32_t i = 0; i < zone_size; ++i) {
        const int32_t source_slot = zone_offset + i;
        const int32_t source_id = slot_block_id(source_slot);
        const int32_t source_count = slot_count(source_slot);
        if (source_id == slot_id && source_count > 0) {
            if (kMaxStack - slot_count_here > 0) {
                write_slot(source_slot, source_id, source_count - 1);
                write_slot(slot, slot_id, slot_count_here + 1);
                queue_redraw();
                break;
            }
        }
    }
}

void CraftingTableMenu::collect_all_matching() {
    // Double click: sweep every slot (hotbar then main) and then the crafting grid for
    // the held block, up to one full stack on the cursor.
    if (!is_holding()) {
        return;
    }
    for (int32_t i = 0; i < kTotalSlots && held_count_ < kMaxStack; ++i) {
        const int32_t slot_id = slot_block_id(i);
        const int32_t slot_count_here = slot_count(i);
        if (slot_id == held_block_id_ && slot_count_here > 0) {
            const int32_t take = std::min(slot_count_here, kMaxStack - held_count_);
            held_count_ += take;
            const int32_t remaining = slot_count_here - take;
            write_slot(i, remaining <= 0 ? 0 : slot_id, remaining <= 0 ? 0 : remaining);
        }
    }
    for (int32_t i = 0; i < kCraftCells && held_count_ < kMaxStack; ++i) {
        if (craft_ids_[static_cast<size_t>(i)] == held_block_id_ &&
            craft_counts_[static_cast<size_t>(i)] > 0) {
            const int32_t take =
                std::min(craft_counts_[static_cast<size_t>(i)], kMaxStack - held_count_);
            held_count_ += take;
            craft_counts_[static_cast<size_t>(i)] -= take;
            if (craft_counts_[static_cast<size_t>(i)] <= 0) {
                craft_ids_[static_cast<size_t>(i)] = 0;
            }
        }
    }
    if (held_block_id_ > 0 && held_count_ > 0) {
        refresh_craft_result();
    }
    queue_redraw();
}

