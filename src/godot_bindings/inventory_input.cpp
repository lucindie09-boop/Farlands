#include "godot_bindings/inventory.hpp"

#include "godot_bindings/block_textures.hpp"
#include "godot_bindings/item_names.hpp"

#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
namespace inv = VoxelEngine::inventory;

void Inventory::_gui_input(const Ref<InputEvent>& event) {
    if (!is_open_ || event.is_null()) {
        return;
    }
    InputEventMouseMotion* const motion = Object::cast_to<InputEventMouseMotion>(event.ptr());
    if (motion != nullptr) {
        const Vector2 at = motion->get_position();
        turn_preview(at);
        const int32_t craft_slot = craft_slot_at_position(at);
        if (craft_slot != hovered_craft_) {
            hovered_craft_ = craft_slot;
            queue_redraw();
        }
        const int32_t slot = slot_at_position(at);
        if (slot != hovered_slot_) {
            hovered_slot_ = slot;
            queue_redraw();
        }
        update_tooltip(slot, craft_slot);
        // A drag action fires when the armed button enters a new slot, not when it leaves one
        // for the background.
        if (drag_button_ >= 0 && slot != drag_last_slot_) {
            if (slot >= 0) {
                handle_drag_action(slot);
            }
            drag_last_slot_ = slot;
        }
        // The same sweep for the crafting cells, tracked separately so one drag can cross both
        // zones without re-firing.
        if (drag_button_ >= 0) {
            if (craft_slot >= 0 && craft_slot != drag_last_craft_) {
                if (craft_slot < inv::kCraftCells) {
                    handle_craft_drag_action(craft_slot);
                    drag_last_craft_ = craft_slot;
                }
            } else if (craft_slot < 0) {
                drag_last_craft_ = -1;
            }
        }
        return;
    }
    InputEventMouseButton* const button = Object::cast_to<InputEventMouseButton>(event.ptr());
    if (button == nullptr) {
        return;
    }
    const Vector2 at = button->get_position();
    const int32_t slot = slot_at_position(at);
    const int32_t craft_slot = craft_slot_at_position(at);
    const int32_t index = static_cast<int32_t>(button->get_button_index());
    if (button->is_pressed()) {
        // The crafting area takes precedence (it never overlaps the regular slots).
        if (craft_slot >= 0) {
            if (craft_slot == inv::kCraftOutput) {
                if (index == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_LEFT) ||
                    index == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_RIGHT)) {
                    const bool shift = Input::get_singleton()->is_key_pressed(Key::KEY_SHIFT);
                    take_craft_output(index == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_LEFT) &&
                                      shift);
                }
            } else if (index == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_LEFT)) {
                left_click_craft_input(craft_slot);
                drag_button_ = static_cast<int32_t>(MouseButton::MOUSE_BUTTON_LEFT);
                drag_shift_ = Input::get_singleton()->is_key_pressed(Key::KEY_SHIFT);
                drag_last_craft_ = craft_slot;
            } else if (index == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_RIGHT)) {
                right_click_craft_input(craft_slot);
                drag_button_ = static_cast<int32_t>(MouseButton::MOUSE_BUTTON_RIGHT);
                drag_shift_ = Input::get_singleton()->is_key_pressed(Key::KEY_SHIFT);
                drag_last_craft_ = craft_slot;
            } else if (index == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_WHEEL_UP) ||
                       index == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_WHEEL_DOWN)) {
                handle_craft_scroll_transfer(craft_slot, event);
            }
            return; // No double-click gather over the crafting area
        }
        // Wheel events first, before any drag-arming logic.
        if (index == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_WHEEL_UP) ||
            index == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_WHEEL_DOWN)) {
            if (slot >= 0) {
                handle_scroll_transfer(slot, event);
            }
            return;
        }
        if (slot >= 0) {
            // Double-click gather: the second press of a double-click sweeps every matching
            // stack into the cursor.
            if (index == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_LEFT) &&
                button->is_double_click() && is_holding()) {
                collect_all_matching();
                return;
            }
            drag_button_ = index;
            drag_shift_ = Input::get_singleton()->is_key_pressed(Key::KEY_SHIFT);
            drag_last_slot_ = slot;
            if (index == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_LEFT)) {
                left_click_slot(slot);
            } else if (index == static_cast<int32_t>(MouseButton::MOUSE_BUTTON_RIGHT)) {
                right_click_slot(slot);
            }
        }
        return;
    }
    // Release: ALWAYS clear the drag state, wherever it lands -- swallowing releases over the
    // crafting area left drags stuck on.
    if (index == drag_button_) {
        drag_button_ = -1;
        drag_shift_ = false;
        drag_last_slot_ = -1;
        drag_last_craft_ = -1;
    }
}

void Inventory::clear_held() {
    held_block_id_ = 0;
    held_count_ = 0;
}

void Inventory::left_click_slot(int32_t slot) {
    selected_slot_ = slot;
    if (slot < inv::kHotbarSize && player_controller_ != nullptr) {
        player_controller_->call("select_hotbar_slot", slot);
    }
    if (Input::get_singleton()->is_key_pressed(Key::KEY_SHIFT)) {
        quick_transfer_slot(slot);
        return;
    }
    const int32_t slot_id = slot_block_id(slot);
    const int32_t stack = slot_count(slot);
    if (!is_holding()) {
        // Pick up the whole stack.
        if (slot_id > 0 && stack > 0) {
            held_block_id_ = slot_id;
            held_count_ = stack;
            set_slot(slot, 0, 0);
        }
    } else if (slot_id == 0) {
        set_slot(slot, held_block_id_, held_count_);
        clear_held();
    } else if (slot_id == held_block_id_) {
        // Same block: merge up to 64, overflow stays in hand.
        const int32_t merged = held_count_ + stack;
        if (merged <= inv::kMaxStack) {
            set_slot(slot, held_block_id_, merged);
            clear_held();
        } else {
            set_slot(slot, held_block_id_, inv::kMaxStack);
            held_count_ = merged - inv::kMaxStack;
        }
    } else {
        // Different block: swap the two stacks.
        set_slot(slot, held_block_id_, held_count_);
        held_block_id_ = slot_id;
        held_count_ = stack;
    }
    queue_redraw();
}

void Inventory::right_click_slot(int32_t slot) {
    const int32_t slot_id = slot_block_id(slot);
    const int32_t stack = slot_count(slot);
    if (!is_holding()) {
        // Pick up half the stack (rounded up), leave the rest.
        if (slot_id > 0 && stack > 0) {
            const int32_t pick = static_cast<int32_t>((stack + 1) / 2.0);
            held_block_id_ = slot_id;
            held_count_ = pick;
            const int32_t rest = stack - pick;
            set_slot(slot, rest <= 0 ? 0 : slot_id, rest <= 0 ? 0 : rest);
        }
    } else {
        try_place_one(slot);
    }
    queue_redraw();
}

bool Inventory::try_place_one(int32_t slot) {
    if (!is_holding()) {
        return false;
    }
    const int32_t slot_id = slot_block_id(slot);
    const int32_t stack = slot_count(slot);
    if (slot_id == 0) {
        set_slot(slot, held_block_id_, 1);
        held_count_ -= 1;
    } else if (slot_id == held_block_id_ && stack < inv::kMaxStack) {
        set_slot(slot, slot_id, stack + 1);
        held_count_ -= 1;
    } else {
        return false; // Incompatible or full
    }
    if (held_count_ <= 0) {
        clear_held();
    }
    queue_redraw();
    return true;
}

void Inventory::try_collect_from_slot(int32_t slot) {
    if (!is_holding()) {
        return;
    }
    const int32_t slot_id = slot_block_id(slot);
    const int32_t stack = slot_count(slot);
    if (slot_id == held_block_id_ && stack > 0) {
        const int32_t space_left = inv::kMaxStack - held_count_;
        if (space_left > 0) {
            const int32_t take = std::min(stack, space_left);
            held_count_ += take;
            set_slot(slot, slot_id, stack - take);
            queue_redraw();
        }
    }
}

void Inventory::handle_drag_action(int32_t slot) {
    // Shift has the highest priority: an explicit modifier overrides the hold-based actions.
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

void Inventory::quick_transfer_slot(int32_t slot) {
    const int32_t slot_id = slot_block_id(slot);
    const int32_t stack = slot_count(slot);
    if (slot_id == 0 || stack == 0) {
        return;
    }
    const bool source_is_hotbar = is_hotbar_slot(slot);
    const int32_t moved = quick_transfer_to_zone(slot_id, stack, !source_is_hotbar);
    if (moved > 0) {
        const int32_t remaining = stack - moved;
        set_slot(slot, remaining <= 0 ? 0 : slot_id, remaining <= 0 ? 0 : remaining);
        queue_redraw();
    }
}

// Move `count` of `block_id` to the target zone: first into existing same-block slots, then
// into the first empty one. Returns how many were actually moved.
int32_t Inventory::quick_transfer_to_zone(int32_t block_id, int32_t count, bool target_is_hotbar) {
    int32_t moved = 0;
    int32_t remaining = count;
    const int32_t zone_size = target_is_hotbar ? inv::kHotbarSize : inv::kInventorySize;
    const int32_t zone_offset = target_is_hotbar ? 0 : inv::kHotbarSize;
    for (int32_t i = 0; i < zone_size && remaining > 0; ++i) {
        const int32_t slot_index = zone_offset + i;
        const int32_t slot_id = slot_block_id(slot_index);
        const int32_t stack = slot_count(slot_index);
        if (slot_id == block_id && stack < inv::kMaxStack) {
            const int32_t add = std::min(remaining, inv::kMaxStack - stack);
            set_slot(slot_index, block_id, stack + add);
            moved += add;
            remaining -= add;
        }
    }
    if (remaining > 0) {
        for (int32_t i = 0; i < zone_size && remaining > 0; ++i) {
            const int32_t slot_index = zone_offset + i;
            if (slot_block_id(slot_index) == 0) {
                const int32_t add = std::min(remaining, inv::kMaxStack);
                set_slot(slot_index, block_id, add);
                moved += add;
                remaining -= add;
                break; // Only one empty slot
            }
        }
    }
    return moved;
}

void Inventory::handle_scroll_transfer(int32_t slot, const Ref<InputEvent>& event) {
    const InputEventMouseButton* const button =
        Object::cast_to<InputEventMouseButton>(event.ptr());
    if (button == nullptr) {
        return;
    }
    const int32_t slot_id = slot_block_id(slot);
    const int32_t stack = slot_count(slot);
    if (button->get_button_index() == MouseButton::MOUSE_BUTTON_WHEEL_DOWN) {
        // Push 1 unit from the hovered slot to the other zone.
        if (slot_id > 0 && stack > 0) {
            const bool source_is_hotbar = is_hotbar_slot(slot);
            const int32_t moved = quick_transfer_to_zone(slot_id, 1, !source_is_hotbar);
            if (moved > 0) {
                const int32_t remaining = stack - moved;
                set_slot(slot, remaining <= 0 ? 0 : slot_id, remaining <= 0 ? 0 : remaining);
                queue_redraw();
            }
        }
        return;
    }
    if (button->get_button_index() != MouseButton::MOUSE_BUTTON_WHEEL_UP || slot_id <= 0) {
        return;
    }
    // Pull 1 unit from the other zone of the same block.
    const bool target_is_hotbar = !is_hotbar_slot(slot);
    const int32_t zone_size = target_is_hotbar ? inv::kHotbarSize : inv::kInventorySize;
    const int32_t zone_offset = target_is_hotbar ? 0 : inv::kHotbarSize;
    for (int32_t i = 0; i < zone_size; ++i) {
        const int32_t source_slot = zone_offset + i;
        const int32_t source_id = slot_block_id(source_slot);
        const int32_t source_stack = slot_count(source_slot);
        if (source_id == slot_id && source_stack > 0) {
            const int32_t target_space = inv::kMaxStack - stack;
            if (target_space > 0) {
                set_slot(source_slot, source_id, source_stack - 1);
                set_slot(slot, slot_id, stack + 1);
                queue_redraw();
                break;
            }
        }
    }
}

void Inventory::collect_all_matching() {
    if (!is_holding()) {
        return;
    }
    for (int32_t i = 0; i < inv::kTotalSlots && held_count_ < inv::kMaxStack; ++i) {
        const int32_t slot_id = slot_block_id(i);
        const int32_t stack = slot_count(i);
        if (slot_id == held_block_id_ && stack > 0) {
            const int32_t take = std::min(stack, inv::kMaxStack - held_count_);
            held_count_ += take;
            const int32_t remaining = stack - take;
            set_slot(i, remaining <= 0 ? 0 : slot_id, remaining <= 0 ? 0 : remaining);
        }
    }
    // And the crafting cells.
    for (int32_t i = 0; i < inv::kCraftCells && held_count_ < inv::kMaxStack; ++i) {
        int32_t& cell_id = craft_ids_[static_cast<size_t>(i)];
        int32_t& cell_count = craft_counts_[static_cast<size_t>(i)];
        if (cell_id == held_block_id_ && cell_count > 0) {
            const int32_t take = std::min(cell_count, inv::kMaxStack - held_count_);
            held_count_ += take;
            cell_count -= take;
            if (cell_count <= 0) {
                cell_id = 0;
            }
        }
    }
    if (held_block_id_ > 0 && held_count_ > 0) {
        refresh_craft_result();
    }
    queue_redraw();
}

// The item under the pointer, as the vanilla tooltip: its name. The whole inventory is ONE
// control, so the hovered slot's name is that control's own `tooltip_text` rather than one
// control per slot; the Tooltips layer reads it and draws the box beside the pointer.
void Inventory::update_tooltip(int32_t slot, int32_t craft_slot) {
    // Nothing is under the pointer while a stack rides the cursor or a drag is running.
    if (is_holding() || drag_button_ >= 0) {
        set_tooltip_text(String());
        return;
    }
    if (craft_slot >= 0) {
        const bool is_output = craft_slot == inv::kCraftOutput;
        const int32_t craft_id =
            is_output ? craft_result_id_ : craft_ids_[static_cast<size_t>(craft_slot)];
        const int32_t craft_count =
            is_output ? craft_result_count_ : craft_counts_[static_cast<size_t>(craft_slot)];
        set_tooltip_text(tooltip_for(craft_id, craft_count));
        return;
    }
    if (slot < 0) {
        set_tooltip_text(String());
        return;
    }
    set_tooltip_text(tooltip_for(slot_block_id(slot), slot_count(slot)));
}

String Inventory::stat_number(double value) {
    if (std::abs(value - std::round(value)) < 1e-6) {
        return String::num_int64(static_cast<int64_t>(std::llround(value)));
    }
    return String::num(value);
}

// A slot's tooltip: what the item is called, then the attack damage it states, in Minecraft's
// own shape. Every number is the registry's (`data/items.json` "attack_damage"), so an edit to
// the data file is what changes a tooltip.
String Inventory::tooltip_for(int32_t block_id, int32_t count) const {
    if (count <= 0) {
        return String();
    }
    const String item_name = ItemNames::display_name(const_cast<Inventory*>(this), block_id);
    PackedStringArray lines;
    lines.push_back(String("[color=") + String(inv::kTooltipName) + String("]") + item_name +
                    String("[/color]"));
    const Dictionary stats = BlockTextures::get_item_stats(block_id);
    const double damage = static_cast<double>(stats.get("attack_damage", 0.0));
    if (damage > 0.0) {
        // The header names the slot the numbers apply from, exactly as vanilla's does; the
        // value keeps its leading space, which is where vanilla's indent comes from.
        lines.push_back(String("[color=") + String(inv::kTooltipNote) +
                        String("]When in main hand:[/color]"));
        lines.push_back(String("[color=") + String(inv::kTooltipStat) + String("] ") +
                        stat_number(damage) + String(" Attack Damage[/color]"));
    }
    return String("\n").join(lines);
}
