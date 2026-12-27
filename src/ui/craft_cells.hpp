#pragma once

// What a click does to a crafting cell and the stack in the player's hand: the
// rules the inventory screen and the crafting table both implement, written once.
//
// They were a near-verbatim pair before this file existed -- the 2x2 grid inside
// the inventory and the 3x3 grid on the table differ in how many cells they have,
// not in what a left click, a right click, a single-unit placement or a sweep
// across a cell does -- so the two screens are now adapters over these functions and
// the rules have tests. src/ui is held engine-free, so nothing here names a window:
// a Stack is two ints, and `max_stack` is a parameter because the two screens read
// it from different places.
//
// The details that are easy to "fix" and must be kept:
//
//   * a left click on a same-block cell MERGES, and one that would pass the stack
//     limit fills the cell and leaves the remainder in the hand -- the cell is the
//     half that gets clamped, not the hand;
//   * a right click with an empty hand takes HALF ROUNDED UP and leaves the rest,
//     so an odd pile of 5 leaves 3 in the hand and 2 behind;
//   * `place_one` and `collect_from_cell` report whether anything moved, because
//     their callers refresh the recipe preview only when something did.

#include <algorithm>
#include <cstdint>

namespace farlands::ui::craft_cells {

struct Stack {
    int32_t id = 0;
    int32_t count = 0;
};

// What `is_holding()` means in both nodes: a block with a positive count. A stack
// whose count ran out is empty even if its id was not cleared yet.
[[nodiscard]] inline bool holding(const Stack& held) { return held.id > 0 && held.count > 0; }

inline void clear(Stack& held) { held = Stack(); }

// Half rounded up, the right-click pick: 5 -> 3.
[[nodiscard]] inline int32_t half_rounded_up(int32_t count) {
    return count > 0 ? (count + 1) / 2 : 0;
}

// Left click on a cell: pick the whole stack up, drop the hand's stack in, merge,
// or swap. Never reports a change, because both callers redraw regardless.
inline void left_click(Stack& cell, Stack& held, int32_t max_stack) {
    if (!holding(held)) {
        if (cell.id > 0 && cell.count > 0) {
            held.id = cell.id;
            held.count = cell.count;
            cell = Stack();
        }
        return;
    }
    if (cell.id == 0) {
        cell = held;
        clear(held);
        return;
    }
    if (cell.id == held.id) {
        const int32_t merged = held.count + cell.count;
        if (merged <= max_stack) {
            cell.count = merged;
            clear(held);
        } else {
            cell.count = max_stack;
            held.count = merged - max_stack;
        }
        return;
    }
    const Stack previous = cell;
    cell = held;
    held = previous;
}

// Move one unit from the hand into the cell. False -- nothing touched -- when the
// hand is empty, the cell holds a different block, or the cell is full.
[[nodiscard]] inline bool place_one(Stack& cell, Stack& held, int32_t max_stack) {
    if (!holding(held)) return false;
    if (cell.id == 0) {
        cell.id = held.id;
        cell.count = 1;
        --held.count;
    } else if (cell.id == held.id && cell.count < max_stack) {
        ++cell.count;
        --held.count;
    } else {
        return false;
    }
    if (held.count <= 0) clear(held);
    return true;
}

// Right click on a cell: take half when empty-handed, otherwise place one unit.
inline void right_click(Stack& cell, Stack& held, int32_t max_stack) {
    if (!holding(held)) {
        if (cell.id > 0 && cell.count > 0) {
            const int32_t pick = half_rounded_up(cell.count);
            held.id = cell.id;
            held.count = pick;
            cell.count -= pick;
            if (cell.count <= 0) cell.id = 0;
        }
        return;
    }
    // The caller redraws either way, so the "nothing moved" answer is not its business.
    (void)place_one(cell, held, max_stack);
}

// Sweep the same block from a cell into the hand, as far as the stack limit allows.
// False when nothing moved (empty hand, another block, or a full hand).
[[nodiscard]] inline bool collect_from_cell(Stack& cell, Stack& held, int32_t max_stack) {
    if (!holding(held)) return false;
    if (cell.id != held.id || cell.count <= 0) return false;
    const int32_t space = max_stack - held.count;
    if (space <= 0) return false;
    const int32_t take = std::min(cell.count, space);
    held.count += take;
    cell.count -= take;
    if (cell.count <= 0) cell.id = 0;
    return true;
}

} // namespace farlands::ui::craft_cells
