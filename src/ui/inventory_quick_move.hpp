#pragma once

// Shift on a slot: the whole stack leaves for the other range. This is the game's
// `Inventory::quick_transfer_slot` and `quick_transfer_to_zone`
// (`src/godot_bindings/inventory_input.cpp`) as a rule without the node:
//
//   - the click moves the stack, not the cursor, so `held` is not read;
//   - the target range is the other one: a hotbar slot sends to the pack, a pack slot
//     sends to the bar, and a crafting cell sends to the pack;
//   - the stack fills same-block slots in slot order first, each up to the stack limit,
//     and then the FIRST empty slot only -- a second empty slot is not used, which is why
//     a full pack leaves part of the stack behind;
//   - what does not fit stays in the source slot.
//
// The plan is a list of writes, so this file owns no storage and the caller decides how
// the slots are read and written. The blank line at each range boundary is the screen's
// own order (`ui/inventory_layout.hpp`): the hotbar is slots 0 to 8.

#include "ui/inventory_layout.hpp"

#include <cstdint>

namespace farlands::ui::quick_move {

// Which range a slot is in, in the screen's drawn order.
enum class Range : std::uint8_t { kHotbar, kPack };

// One slot's contents after the move.
struct Stack {
    int32_t id = 0;
    int32_t count = 0;
};

// One slot to write, and what it holds once the move is done.
struct Write {
    int32_t slot = 0;
    int32_t id = 0;
    int32_t count = 0;
};

// The most writes a move can make: every slot of one range, plus the source itself.
inline constexpr int32_t kMaxWrites = inventory_layout::kTotalSlots + 1;

struct Plan {
    Write writes[kMaxWrites]{};
    int32_t count = 0;  // writes filled
    int32_t moved = 0;  // items that left the source
    [[nodiscard]] bool empty() const { return count == 0; }
};

[[nodiscard]] inline Range range_of(int32_t slot) {
    return slot < inventory_layout::kHotbarSize ? Range::kHotbar : Range::kPack;
}

[[nodiscard]] inline Range other(Range range) {
    return range == Range::kHotbar ? Range::kPack : Range::kHotbar;
}

[[nodiscard]] inline int32_t zone_begin(Range range) {
    return range == Range::kHotbar ? 0 : inventory_layout::kHotbarSize;
}

[[nodiscard]] inline int32_t zone_size(Range range) {
    return range == Range::kHotbar ? inventory_layout::kHotbarSize
                                   : inventory_layout::kInventorySize;
}

[[nodiscard]] inline bool in_zone(int32_t slot, Range range) {
    return slot >= zone_begin(range) && slot < zone_begin(range) + zone_size(range);
}

// Records a write, or replaces the one already planned for that slot, so a slot is written
// once however many parts of a move land in it.
inline void put(Plan& plan, int32_t slot, int32_t id, int32_t count) {
    for (int32_t i = 0; i < plan.count; ++i) {
        if (plan.writes[i].slot == slot) {
            plan.writes[i].id = id;
            plan.writes[i].count = count;
            return;
        }
    }
    if (plan.count >= kMaxWrites) return;
    plan.writes[plan.count++] = Write{slot, id, count};
}

// What a slot holds, counting the plan's own writes: a move that fills two slots must see
// the first one full when it looks for room in the second pass.
template <typename Read>
[[nodiscard]] inline Stack stack_at(const Plan& plan, int32_t slot, Read& read) {
    for (int32_t i = 0; i < plan.count; ++i) {
        if (plan.writes[i].slot == slot) return Stack{plan.writes[i].id, plan.writes[i].count};
    }
    return read(slot);
}

// Fills `count` of `id` into `to` and returns how many fit. Same-block slots first, in slot
// order, then one empty slot.
template <typename Read>
inline int32_t fill(int32_t id, int32_t count, Range to, int32_t max_stack, Read& read,
                    Plan& plan) {
    if (id <= 0 || count <= 0 || max_stack <= 0) return 0;
    const int32_t begin = zone_begin(to);
    const int32_t end = begin + zone_size(to);
    int32_t remaining = count;
    for (int32_t slot = begin; slot < end && remaining > 0; ++slot) {
        const Stack there = stack_at(plan, slot, read);
        if (there.id != id || there.count >= max_stack) continue;
        const int32_t room = max_stack - there.count;
        const int32_t add = remaining < room ? remaining : room;
        put(plan, slot, id, there.count + add);
        remaining -= add;
    }
    if (remaining <= 0) return count;
    for (int32_t slot = begin; slot < end; ++slot) {
        if (stack_at(plan, slot, read).id != 0) continue;
        const int32_t add = remaining < max_stack ? remaining : max_stack;
        put(plan, slot, id, add);
        remaining -= add;
        break;  // Only one empty slot, as the game's quick transfer uses.
    }
    return count - remaining;
}

// A whole stack from `from` to the other range: the writes, with the source set to what is
// left. Empty when the slot is empty or nothing fitted.
template <typename Read>
[[nodiscard]] inline Plan transfer_stack(int32_t from, int32_t max_stack, Read read) {
    Plan plan;
    const Stack there = read(from);
    if (there.id <= 0 || there.count <= 0) return plan;
    const Range to = other(range_of(from));
    plan.moved = fill(there.id, there.count, to, max_stack, read, plan);
    if (plan.moved > 0) {
        const int32_t left = there.count - plan.moved;
        put(plan, from, left > 0 ? there.id : 0, left > 0 ? left : 0);
    }
    return plan;
}

// The crafting cells' half: the stack goes to the pack, and the cell keeps what did not fit
// (the game's `shift_craft_input_to_inventory`). The cell is not in the pack, so no source
// write is needed here -- the caller sets the cell from `moved`.
template <typename Read>
[[nodiscard]] inline Plan transfer_to_pack(int32_t id, int32_t count, int32_t max_stack,
                                           Read read) {
    Plan plan;
    plan.moved = fill(id, count, Range::kPack, max_stack, read, plan);
    return plan;
}

}  // namespace farlands::ui::quick_move
