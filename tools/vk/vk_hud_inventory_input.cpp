// The inventory screen's pointer: the slot under the cursor, the four click gestures the game
// has (`inventory_input.cpp`) and the wheel. Split from `vk_hud_input.cpp` at the 500-line cap,
// along the responsibility -- that file owns the keys and the screens, this one owns what a
// press and a notch do to the pack while it is open.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_actions.hpp"
#include "tools/vk/vk_hud_internal.hpp"

#include "ui/craft_cells.hpp"
#include "ui/inventory_layout.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

using hud_detail::kMaxStack;

void Hud::inventory_pointer(Window* window, VoxelEngine::Inventory& inventory, int& held_block,
                            double wheel_notches) {
    // With the screen open the cursor picks: hovering marks a slot, and a click on a
    // bar slot selects it, so the editor then places that block.
    uint32_t win_w = 0;
    uint32_t win_h = 0;
    window->window_size(win_w, win_h);
    window->cursor_pos(mouse_x_, mouse_y_);
    if (win_w == 0 || win_h == 0) {
        hover_slot_ = -1;
        return;
    }
    // The cursor is in window pixels; the screen is drawn in framebuffer pixels, and
    // the ratio between them is the display scale. The panel geometry is the one the
    // last frame drew, so the mark lands where the cursor is.
    const float px = static_cast<float>(mouse_x_) * static_cast<float>(extent_.width)
                   / static_cast<float>(win_w);
    const float py = static_cast<float>(mouse_y_) * static_cast<float>(extent_.height)
                   / static_cast<float>(win_h);
    // The table is a screen of its own: its nine cells are drawn from `crafting_table_layout`
    // at its own origin, so the press is hit-tested there and the pack's four-cell test never
    // sees a click made over the 3x3. The two down flags are kept current so that the frame
    // after the table closes does not read as a fresh edge.
    if (table_open_) {
        const bool table_select = window->mouse_down(MouseButton::kLeft);
        const bool table_right = window->mouse_down(MouseButton::kRight);
        // The drawn cursor reads the same two numbers the press does.
        cursor_x_ = px;
        cursor_y_ = py;
        if ((table_select && !select_down_) || (table_right && !right_down_)) {
            table_click(px, py, table_right && !right_down_);
        }
        select_down_ = table_select;
        right_down_ = table_right;
        hover_slot_ = -1;
        return;
    }
    float panel_x = 0.0f;
    float panel_y = 0.0f;
    float panel_scale = 1.0f;
    panel_geometry(panel_x, panel_y, panel_scale);
    hover_slot_ = farlands::ui::inventory_layout::slot_at(px, py, panel_x, panel_y, panel_scale);
    cursor_x_ = px;
    cursor_y_ = py;
    // The tooltip's box goes beside the same pointer the hit test reads.
    pointer_x_ = px;
    pointer_y_ = py;
    pointer_known_ = true;

    // The drop key is NOT this screen's: the game's bar returns early while the inventory is
    // open, so Q does nothing here. V1 used to drop from the hovered slot, which the game never
    // offers, and the drop is the bar's own when the screen is closed.

    // A click on the press edge: the crafting cells take the game's click rules, the
    // output takes one result, and the 36 slots move their stacks the same way. Shift turns
    // the left press into a transfer instead, and it has the highest priority: the game's
    // `handle_drag_action` reads the modifier before any hold-based action.
    const bool select = window->mouse_down(MouseButton::kLeft);
    const bool right = window->mouse_down(MouseButton::kRight);
    const bool left_edge = select && !select_down_;
    const bool right_edge = right && !right_down_;
    const bool shift = window->key_down(Key::kLeftShift);
    const int32_t craft_cell = farlands::ui::inventory_layout::craft_slot_at(
        px, py, panel_x, panel_y, panel_scale);
    const bool over_craft = craft_cell >= 0 &&
                            craft_cell < farlands::ui::inventory_layout::kCraftCells;
    // The wheel, before any press: a notch pushes one item out of the hovered slot and the
    // other way pulls one of the same block in (`inventory_input.cpp:93-100`). Over a grid cell
    // it moves one item between the hand and the cell.
    const int32_t notches = static_cast<int32_t>(wheel_notches);
    for (int32_t i = 0; i < (notches < 0 ? -notches : notches); ++i) {
        if (over_craft) {
            wheel_craft(craft_cell, notches > 0);
        } else if (hover_slot_ >= 0) {
            wheel_move(inventory, hover_slot_, notches > 0);
        }
    }
    // A double-click gathers: the second left press on the same slot inside 0.35 s, with a stack
    // in the hand, sweeps every matching stack in (`collect_all_matching`). V1 had no path for
    // it, so a held stack was refilled one click at a time.
    bool gathered = false;
    if (left_edge && !shift && hover_slot_ >= 0 &&
        farlands::ui::craft_cells::holding(hand_)) {
        if (last_press_slot_ == hover_slot_ && now_ - last_press_time_ <= 0.35) {
            collect_matching(inventory, held_block);
            gathered = true;
        }
        last_press_slot_ = hover_slot_;
        last_press_time_ = now_;
    }
    if ((left_edge || right_edge) && !gathered) {
        const bool is_right = right_edge;
        if (over_craft) {
            const auto cell = static_cast<size_t>(craft_cell);
            if (is_right) {
                farlands::ui::craft_cells::right_click(craft_[cell], hand_, kMaxStack);
            } else if (shift) {
                shift_craft_to_pack(inventory, craft_cell);
            } else {
                farlands::ui::craft_cells::left_click(craft_[cell], hand_, kMaxStack);
            }
        } else if (craft_cell == farlands::ui::inventory_layout::kCraftOutput) {
            if (!is_right) {
                // Shift on the output crafts as many results as the grid allows, which is
                // the game's `take_craft_output(craft_all)`.
                if (shift) {
                    shift_craft_all();
                } else {
                    take_output();
                }
            }
        } else if (hover_slot_ >= 0) {
            if (!is_right && shift) {
                shift_move(inventory, hover_slot_, held_block);
            } else {
                click_slot(inventory, hover_slot_, is_right, held_block);
            }
        }
        // With shift, the press also arms the drag: every new target the pointer crosses
        // moves too, so one gesture empties a whole row. `drag_last_slot_` starts at the
        // target this press has already moved.
        drag_moves_ = 0;
        drag_shift_ = left_edge && shift;
        // The button the press used is the button the drag runs with, which is the game's own
        // `drag_button_`: a right press places one item in each slot it enters, a left press
        // sweeps matching stacks into the hand.
        drag_button_ = right_edge ? 2 : left_edge ? 1 : 0;
        drag_last_slot_ = drag_button_ == 0 ? -1
                        : over_craft       ? kDragCraftBase + craft_cell
                        : hover_slot_ >= 0 ? hover_slot_
                                           : -1;
    }
    // The drag's own branch, while the button it was pressed with is still held: each new slot
    // the pointer enters re-runs that button's action (`handle_drag_action`). Shift keeps its
    // priority, and both branches need a held stack, as the game's do.
    if (drag_button_ != 0) {
        const int32_t target = over_craft      ? kDragCraftBase + craft_cell
                             : hover_slot_ >= 0 ? hover_slot_
                                                : -1;
        const bool still_down = drag_button_ == 2 ? right : select;
        if (still_down && target >= 0 && target != drag_last_slot_) {
            drag_last_slot_ = target;
            bool moved = false;
            if (target >= kDragCraftBase) {
                const int32_t cell = target - kDragCraftBase;
                if (drag_shift_) {
                    moved = shift_craft_to_pack(inventory, cell) > 0;
                } else {
                    if (drag_button_ == 2) {
                        farlands::ui::craft_cells::right_click(craft_[cell], hand_, kMaxStack);
                    } else {
                        farlands::ui::craft_cells::left_click(craft_[cell], hand_, kMaxStack);
                    }
                    moved = true;
                }
            } else if (drag_shift_) {
                moved = shift_move(inventory, target, held_block) > 0;
            } else if (farlands::ui::craft_cells::holding(hand_)) {
                click_slot(inventory, target, drag_button_ == 2, held_block);
                moved = true;
            }
            if (moved) ++drag_moves_;
        }
        if (!select && !right) {
            // The release ends the gesture wherever it lands, as the game's does.
            if (drag_moves_ > 0) {
                std::printf("[v1] %s-drag: %d slot(s)\n", drag_button_ == 2 ? "right" : "left",
                            drag_moves_);
                std::fflush(stdout);
            }
            drag_button_ = 0;
            drag_shift_ = false;
            drag_last_slot_ = -1;
            drag_moves_ = 0;
        }
    }
    select_down_ = select;
    right_down_ = right;
}

} // namespace detail
} // namespace vk1
