// The crafting table screen's pointer: the game's `CraftingTableMenu::_gui_input` and its
// slot/grid handlers as one poll per frame. The panel's own art carries the 36 inventory
// slots (`crafting_table_layout::slot_at`), the nine cells and the output are the grid's,
// and the rules are the shared ones -- `craft_cells` for a cell or a slot stack,
// `quick_move` for shift, `hud_detail`'s slot helpers for the pack. Split from
// `vk_hud_crafting.cpp`, which owns the draw, at the line cap.
//
// What this adds over the press-only `table_click` it replaces: the inventory rows are
// drawn AND clickable (they never were -- the panel art always showed them), the wheel
// moves one unit between a cell and the zones or between the zones themselves, shift
// returns a cell's stack or crafts the grid all the way, a double-click gathers every
// matching stack, and one drag can cross slots and cells without re-firing.

#include "src/client/ui/vk_hud.hpp"

#include "src/client/player/vk_actions.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/platform/vk_window.hpp"

#include "ui/craft_cells.hpp"
#include "ui/crafting_table_layout.hpp"
#include "ui/inventory_quick_move.hpp"
#include "ui/ui_scale.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {

using namespace hud_detail;
namespace cells = farlands::ui::craft_cells;
namespace tlayout = farlands::ui::crafting_table_layout;
namespace quick_move = farlands::ui::quick_move;

void HudScreens::table_pointer(Window* window, VoxelEngine::Inventory& inventory,
                               int& held_block, float px, float py, double wheel_notches) {
    if (!table_open_ || window == nullptr) {
        return;
    }
    // The drawn cursor reads the same numbers the press does.
    cursor_x_ = px;
    cursor_y_ = py;
    hud_->pointer_.x = px;
    hud_->pointer_.y = py;
    hud_->pointer_.known = true;

    const float scale = hud_->scale_;
    const float panel_x = farlands::ui::ui_scale::centered_origin(
        static_cast<float>(hud_->extent_.width), static_cast<float>(tlayout::kPanelWidth),
        scale);
    const float panel_y = farlands::ui::ui_scale::centered_origin(
        static_cast<float>(hud_->extent_.height), static_cast<float>(tlayout::kPanelHeight),
        scale);
    const double local_x = static_cast<double>((px - panel_x) / scale);
    const double local_y = static_cast<double>((py - panel_y) / scale);
    const int32_t slot = tlayout::slot_at(local_x, local_y);
    const int32_t cell = tlayout::cell_at(local_x, local_y);
    // The output is its own box outside the 3x3, the same rectangle the preview is drawn in.
    const bool over_output =
        cell < 0 && local_x >= static_cast<double>(tlayout::kOutX) &&
        local_y >= static_cast<double>(tlayout::kOutY) &&
        local_x < static_cast<double>(tlayout::kOutX + tlayout::kOutSize) &&
        local_y < static_cast<double>(tlayout::kOutY + tlayout::kOutSize);
    table_hover_slot_ = slot;

    const bool select = window->mouse_down(MouseButton::kLeft);
    const bool right = window->mouse_down(MouseButton::kRight);
    const bool left_edge = select && !hud_->pointer_.select_down;
    const bool right_edge = right && !hud_->pointer_.right_down;
    const bool shift = window->key_down(Key::kLeftShift);

    // The wheel, before any press: over a cell it moves one unit between the cell and the
    // inventory zones; over a slot it is the pack screen's own zone transfer. The craft
    // area wins because the two never overlap.
    const int32_t notches = static_cast<int32_t>(wheel_notches);
    for (int32_t i = 0; i < (notches < 0 ? -notches : notches); ++i) {
        if (cell >= 0) {
            table_wheel_cell(inventory, cell, notches > 0);
        } else if (slot >= 0) {
            wheel_move(inventory, slot, notches > 0);
        }
    }

    // A double-click gathers: the second left press on the same slot inside 0.35 s, with a
    // stack in the hand, sweeps every matching stack -- the 36 slots and then the grid
    // (`collect_all_matching`). The crafting area is excluded, as the game's is.
    bool gathered = false;
    if (left_edge && !shift && slot >= 0 && cells::holding(hand_)) {
        if (last_press_slot_ == slot && hud_->now_ - last_press_time_ <= 0.35) {
            table_collect_all(inventory, held_block);
            gathered = true;
        }
        last_press_slot_ = slot;
        last_press_time_ = hud_->now_;
    }

    if ((left_edge || right_edge) && !gathered) {
        const bool is_right = right_edge;
        if (cell >= 0) {
            // An input cell: the shared click rules, with shift on a left press returning
            // the cell's stack to the inventory instead.
            cells::Stack& target = table_cells_[static_cast<size_t>(cell)];
            if (!is_right && shift) {
                table_shift_cell(inventory, cell);
            } else if (is_right) {
                cells::right_click(target, hand_, kMaxStack);
                refresh_table_result();
            } else {
                cells::left_click(target, hand_, kMaxStack);
                refresh_table_result();
            }
            drag_.moves = 0;
            drag_.shift = left_edge && shift;
            drag_.button = is_right ? 2 : 1;
            drag_.last_slot = kDragCraftBase + cell;
        } else if (over_output) {
            // Both buttons take a result; shift on a left press crafts all the grid allows
            // (`take_craft_output(craft_all)`). The output never arms a drag.
            table_take_output(left_edge && shift);
        } else if (slot >= 0) {
            if (!is_right && slot < VoxelEngine::Inventory::HOTBAR_SIZE) {
                // The game's `left_click_slot` selects the bar slot it was pressed on.
                inventory.select_slot(slot);
                held_block = static_cast<int>(inventory.get_selected_block());
            }
            if (!is_right && shift) {
                shift_move(inventory, slot, held_block);
            } else {
                click_slot(inventory, slot, is_right, held_block);
            }
            drag_.moves = 0;
            drag_.shift = left_edge && shift;
            drag_.button = is_right ? 2 : 1;
            drag_.last_slot = slot;
        }
    }

    // The drag's own branch, while the button it was pressed with is still held: each new
    // target the pointer enters re-runs that button's action (`handle_drag_action` /
    // `handle_craft_drag_action`). One target space -- slots are themselves, cells ride
    // above them on `kDragCraftBase`, and the output is never a target.
    if (drag_.button != 0) {
        const bool still_down = drag_.button == 2 ? right : select;
        const int32_t target = cell >= 0 ? kDragCraftBase + cell : slot;
        // The last target is tracked even when it is none, so leaving a cell and coming
        // back re-fires it -- the game's `drag_.last_slot`/`drag_last_craft_` reset on -1.
        if (still_down && target != drag_.last_slot) {
            drag_.last_slot = target;
            bool moved = false;
            if (target >= kDragCraftBase) {
                const int32_t c = target - kDragCraftBase;
                cells::Stack& stack = table_cells_[static_cast<size_t>(c)];
                if (drag_.button == 2) {
                    moved = cells::holding(hand_) &&
                            cells::place_one(stack, hand_, kMaxStack);
                } else if (drag_.shift) {
                    moved = table_shift_cell(inventory, c) > 0;
                } else if (cells::holding(hand_)) {
                    moved = cells::collect_from_cell(stack, hand_, kMaxStack);
                }
                if (moved) refresh_table_result();
            } else if (target >= 0) {
                if (drag_.shift) {
                    moved = shift_move(inventory, target, held_block) > 0;
                } else {
                    // A Stack view of the slot, so the same place/collect rules run.
                    cells::Stack view{};
                    view.id = inv_slot_id(inventory, target);
                    view.count = inv_slot_count(inventory, target);
                    if (drag_.button == 2) {
                        moved = cells::place_one(view, hand_, kMaxStack);
                    } else if (cells::holding(hand_)) {
                        moved = cells::collect_from_cell(view, hand_, kMaxStack);
                    }
                    inv_store(inventory, target, view.count > 0 ? view.id : 0,
                              view.count > 0 ? view.count : 0);
                }
            }
            if (moved) ++drag_.moves;
        }
        if (!select && !right) {
            // The release ends the gesture wherever it lands, as the game's does.
            if (drag_.moves > 0) {
                std::printf("[v1] table %s-drag: %d slot(s)\n",
                            drag_.button == 2 ? "right" : "left", drag_.moves);
                std::fflush(stdout);
            }
            drag_.button = 0;
            drag_.shift = false;
            drag_.last_slot = -1;
            drag_.moves = 0;
        }
    }
    hud_->pointer_.select_down = select;
    hud_->pointer_.right_down = right;
}

void HudScreens::table_wheel_cell(VoxelEngine::Inventory& inventory, int32_t cell,
                                  bool out) {
    cells::Stack& stack = table_cells_[static_cast<size_t>(cell)];
    if (out) {
        // Down pushes one unit out of the cell into the inventory, hotbar first
        // (`handle_craft_scroll_transfer`).
        if (stack.count <= 0) return;
        int32_t moved = inv_zone_add(inventory, stack.id, 1, true);
        if (moved == 0) {
            moved = inv_zone_add(inventory, stack.id, 1, false);
        }
        if (moved > 0) {
            --stack.count;
            if (stack.count <= 0) cells::clear(stack);
            refresh_table_result();
        }
        return;
    }
    // Up pulls one matching unit out of the inventory into the cell, hotbar row first.
    if (stack.id <= 0) return;
    for (int32_t s = 0; s < tlayout::kTotalSlots; ++s) {
        const int32_t have = inv_slot_count(inventory, s);
        // The game's own check reads the SOURCE slot's room rather than the cell's; kept
        // as written (`crafting_table_menu_craft.cpp:379`).
        if (inv_slot_id(inventory, s) == stack.id && have > 0 && kMaxStack - have > 0) {
            ++stack.count;
            inv_store(inventory, s, have - 1 <= 0 ? 0 : stack.id, have - 1);
            refresh_table_result();
            break;
        }
    }
}

void HudScreens::table_collect_all(VoxelEngine::Inventory& inventory, int& held_block) {
    // `collect_all_matching`: sweep every slot (hotbar then main) and then the crafting
    // grid for the held block, up to one full stack on the cursor.
    if (!cells::holding(hand_)) {
        return;
    }
    const int32_t id = hand_.id;
    int32_t moved = 0;
    for (int32_t slot = 0; slot < tlayout::kTotalSlots && hand_.count < kMaxStack; ++slot) {
        const int32_t have = inv_slot_count(inventory, slot);
        if (inv_slot_id(inventory, slot) != id || have <= 0) continue;
        const int32_t take = std::min(have, kMaxStack - hand_.count);
        hand_.count += take;
        inv_store(inventory, slot, have - take <= 0 ? 0 : id, have - take);
        moved += take;
    }
    for (int32_t cell = 0; cell < tlayout::kCellCount && hand_.count < kMaxStack; ++cell) {
        cells::Stack& stack = table_cells_[static_cast<size_t>(cell)];
        if (stack.count <= 0 || stack.id != id) continue;
        const int32_t take = std::min(stack.count, kMaxStack - hand_.count);
        hand_.count += take;
        stack.count -= take;
        moved += take;
        if (stack.count <= 0) cells::clear(stack);
    }
    if (id > 0 && hand_.count > 0) {
        refresh_table_result();
    }
    held_block = static_cast<int>(inventory.get_selected_block());
    std::printf("[v1] table double-click: %d of block %d gathered, the hand holds %d\n", moved,
                id, hand_.count);
    std::fflush(stdout);
}

int32_t HudScreens::table_shift_cell(VoxelEngine::Inventory& inventory, int32_t cell) {
    // `shift_craft_input_to_inventory`: the cell's whole stack goes to the inventory, the
    // hotbar zone first and then the pack, and the cell keeps what did not fit.
    if (cell < 0 || cell >= tlayout::kCellCount) return 0;
    cells::Stack& stack = table_cells_[static_cast<size_t>(cell)];
    if (!cells::holding(stack)) return 0;
    const int32_t id = stack.id;
    const int32_t count = stack.count;
    const quick_move::Plan plan = craft_stack_plan(inventory, id, count);
    if (plan.moved <= 0) return 0;
    apply_shift_plan(inventory, plan);
    stack.count = count - plan.moved;
    if (stack.count <= 0) cells::clear(stack);
    refresh_table_result();
    std::printf("[v1] table shift-move: block %d x%d cell %d -> inventory, %d left\n", id,
                plan.moved, cell, stack.count);
    std::fflush(stdout);
    return plan.moved;
}

void HudScreens::table_take_output(bool craft_all) {
    // `take_craft_output`: the result is taken once, or repeatedly on a shift press, while
    // the grid still makes one and the cursor has room for it. What it spends is remembered
    // first, so the drained cells and the preview itself can come apart afterwards -- the
    // game's own spend pass at the foot of the same function.
    int32_t before_ids[tlayout::kCellCount] = {};
    int32_t before_counts[tlayout::kCellCount] = {};
    for (int32_t i = 0; i < tlayout::kCellCount; ++i) {
        before_ids[i] = table_cells_[i].id;
        before_counts[i] = table_cells_[i].count;
    }
    const int32_t before_output =
        table_result_.count > 0 ? table_result_.id : 0;
    int32_t made = 0;
    while (table_recipe_ != nullptr && table_result_.count > 0) {
        if (cells::holding(hand_) &&
            (hand_.id != table_result_.id ||
             hand_.count + table_result_.count > kMaxStack)) {
            break;
        }
        VoxelEngine::CraftCellState grid[tlayout::kCellCount] = {};
        for (int32_t i = 0; i < tlayout::kCellCount; ++i) {
            grid[i].id = static_cast<VoxelEngine::BlockID>(table_cells_[i].id);
            grid[i].count = table_cells_[i].count;
        }
        if (!VoxelEngine::consume_grid(*table_recipe_, grid, tlayout::kCells)) {
            break;
        }
        for (int32_t i = 0; i < tlayout::kCellCount; ++i) {
            table_cells_[i].id = static_cast<int32_t>(grid[i].id);
            table_cells_[i].count = grid[i].count;
            if (grid[i].count <= 0) {
                cells::clear(table_cells_[i]);
            }
        }
        if (cells::holding(hand_)) {
            hand_.count += table_result_.count;
        } else {
            hand_.id = table_result_.id;
            hand_.count = table_result_.count;
        }
        ++made;
        refresh_table_result();
        if (!craft_all) {
            break;
        }
    }
    if (made > 0) {
        std::printf("[v1] table: took %d x %d into the hand\n", made, hand_.id);
        std::fflush(stdout);
        // The cells the crafts drained and the preview the grid can no longer make.
        for (int32_t i = 0; i < tlayout::kCellCount; ++i) {
            if (before_counts[i] > 0 && table_cells_[i].count <= 0 && before_ids[i] > 0) {
                hud_->fx_.spend_table_icon(i, before_ids[i]);
            }
        }
        if (before_output > 0 && table_result_.count <= 0) {
            hud_->fx_.spend_table_icon(tlayout::kCellCount, before_output);
        }
    }
}

} // namespace detail
} // namespace vk1
