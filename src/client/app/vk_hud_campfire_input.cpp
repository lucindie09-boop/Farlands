// The campfire screen's pointer: the game's furnace-menu rules as one poll per
// frame, on the same shared pieces the table's pointer uses -- `craft_cells`
// for the click and drag rules, `quick_move` for shift, `hud_detail`'s slot
// helpers for the pack.
//
// The three stations are the fire's own slots in the store, so a click writes
// the world state directly and nothing here needs a "commit" step: closing the
// menu leaves the items where they were put. The output is take-only, the
// furnace's own rule -- a result is picked up, never placed.
//
// Target encoding for the drag and the double-click: inventory slots are
// themselves (0..35), stations ride above them at kStationDragBase + station,
// the same trick `kDragCraftBase` plays for the table's cells.

#include "src/client/app/vk_hud.hpp"

#include "src/client/base/vk_actions.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/base/vk_window.hpp"

#include "core/campfire.hpp"
#include "ui/campfire_layout.hpp"
#include "ui/craft_cells.hpp"
#include "ui/inventory_quick_move.hpp"
#include "ui/ui_scale.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {

using namespace hud_detail;
namespace cells = farlands::ui::craft_cells;
namespace clayout = farlands::ui::campfire_layout;
namespace quick_move = farlands::ui::quick_move;

namespace {

// Drag/double-click target for station `s`: above the 36 slots, like the
// table's kDragCraftBase is above its own.
constexpr int32_t kStationDragBase = 200;

// A station's store slot as the shared click rules' Stack, and back. The two
// structs are the same two ints; the copy is what keeps `core/campfire.hpp`
// free of the ui layer's type.
cells::Stack station_view(const VoxelEngine::CampfireSlot& slot) {
    return cells::Stack{slot.id, slot.count};
}
void station_store(VoxelEngine::CampfireSlot& slot, const cells::Stack& view) {
    slot.id = view.id;
    slot.count = view.count;
}

// The output's take: left picks up as much as the hand can hold of the same
// item, right picks up one -- the furnace's own two gestures.
void take_from_station(cells::Stack& out, cells::Stack& hand) {
    if (!cells::holding(out)) return;
    if (!cells::holding(hand)) {
        const int32_t take = out.count;
        hand.id = out.id;
        hand.count = take;
        cells::clear(out);
        return;
    }
    if (hand.id != out.id || hand.count >= kMaxStack) return;
    const int32_t take = std::min(out.count, kMaxStack - hand.count);
    hand.count += take;
    out.count -= take;
    if (out.count <= 0) cells::clear(out);
}

} // namespace

void HudScreens::campfire_station_click(int32_t station, bool right) {
    VoxelEngine::CampfireState* fire = open_fire();
    if (fire == nullptr || station < 0 || station > 2) return;
    VoxelEngine::CampfireSlot& slot =
        station == 0 ? fire->input : station == 1 ? fire->fuel : fire->output;
    cells::Stack view = station_view(slot);
    if (station == 2) {
        if (!right) {
            take_from_station(view, hand_);
        } else if (cells::holding(view)) {
            // Right takes one, the same gesture the output's left takes all of.
            cells::Stack one{view.id, 1};
            if (!cells::holding(hand_)) {
                hand_ = one;
            } else if (hand_.id == one.id && hand_.count < kMaxStack) {
                ++hand_.count;
            } else {
                return;
            }
            --view.count;
            if (view.count <= 0) cells::clear(view);
        }
    } else if (right) {
        cells::right_click(view, hand_, kMaxStack);
    } else {
        cells::left_click(view, hand_, kMaxStack);
    }
    station_store(slot, view);
}

int32_t HudScreens::campfire_shift_station(VoxelEngine::Inventory& inventory,
                                           int32_t station) {
    VoxelEngine::CampfireState* fire = open_fire();
    if (fire == nullptr || station < 0 || station > 1) return 0;
    VoxelEngine::CampfireSlot& slot = station == 0 ? fire->input : fire->fuel;
    if (slot.count <= 0) return 0;
    const int32_t id = slot.id;
    const int32_t count = slot.count;
    const quick_move::Plan plan = craft_stack_plan(inventory, id, count);
    if (plan.moved <= 0) return 0;
    apply_shift_plan(inventory, plan);
    slot.count = count - plan.moved;
    if (slot.count <= 0) {
        slot.id = 0;
        slot.count = 0;
    }
    std::printf("[v1] campfire shift-move: block %d x%d station %d -> inventory, %d left\n",
                id, plan.moved, station, slot.count);
    std::fflush(stdout);
    return plan.moved;
}

void HudScreens::campfire_wheel_station(VoxelEngine::Inventory& inventory, int32_t station,
                                        bool out) {
    VoxelEngine::CampfireState* fire = open_fire();
    if (fire == nullptr || station < 0 || station > 2) return;
    VoxelEngine::CampfireSlot& slot =
        station == 0 ? fire->input : station == 1 ? fire->fuel : fire->output;
    if (slot.count <= 0 || slot.id <= 0) return;
    if (out) {
        // Down pushes one unit out of the station into the inventory, hotbar
        // first then the pack -- the table cell's own rule.
        int32_t moved = inv_zone_add(inventory, slot.id, 1, true);
        if (moved == 0) {
            moved = inv_zone_add(inventory, slot.id, 1, false);
        }
        if (moved > 0) {
            --slot.count;
            if (slot.count <= 0) {
                slot.id = 0;
                slot.count = 0;
            }
        }
        return;
    }
    // Up pulls one matching unit out of the inventory. The output never takes
    // things in, so stations 0 and 1 only.
    if (station == 2 || slot.count >= kMaxStack) return;
    for (int32_t s = 0; s < clayout::kTotalSlots; ++s) {
        const int32_t have = inv_slot_count(inventory, s);
        if (inv_slot_id(inventory, s) == slot.id && have > 0) {
            ++slot.count;
            inv_store(inventory, s, have - 1 <= 0 ? 0 : slot.id, have - 1);
            break;
        }
    }
}

void HudScreens::campfire_pointer(Window* window, VoxelEngine::Inventory& inventory,
                                  int& held_block, float px, float py,
                                  double wheel_notches) {
    if (!campfire_open_ || window == nullptr) {
        return;
    }
    cursor_x_ = px;
    cursor_y_ = py;
    hud_->pointer_.x = px;
    hud_->pointer_.y = py;
    hud_->pointer_.known = true;

    const float scale = hud_->scale_;
    const float panel_x = farlands::ui::ui_scale::centered_origin(
        static_cast<float>(hud_->extent_.width), static_cast<float>(clayout::kPanelWidth),
        scale);
    const float panel_y = farlands::ui::ui_scale::centered_origin(
        static_cast<float>(hud_->extent_.height), static_cast<float>(clayout::kPanelHeight),
        scale);
    const double local_x = static_cast<double>((px - panel_x) / scale);
    const double local_y = static_cast<double>((py - panel_y) / scale);
    const int32_t station = clayout::station_at(local_x, local_y);
    const int32_t slot = clayout::slot_at(local_x, local_y);
    campfire_hover_station_ = station;
    hud_->pointer_.hover_slot = slot;

    const bool select = window->mouse_down(MouseButton::kLeft);
    const bool right = window->mouse_down(MouseButton::kRight);
    const bool left_edge = select && !hud_->pointer_.select_down;
    const bool right_edge = right && !hud_->pointer_.right_down;
    const bool shift = window->key_down(Key::kLeftShift);

    // The wheel, before any press: over a station it moves one unit between the
    // station and the inventory zones; over a slot it is the pack screen's own
    // zone transfer. The stations win because the two never overlap.
    const int32_t notches = static_cast<int32_t>(wheel_notches);
    for (int32_t i = 0; i < (notches < 0 ? -notches : notches); ++i) {
        if (station >= 0) {
            campfire_wheel_station(inventory, station, notches > 0);
        } else if (slot >= 0) {
            wheel_move(inventory, slot, notches > 0);
        }
    }

    // A double-click gathers: the second left press on the same target inside
    // 0.35 s, with a stack in the hand, sweeps every matching stack -- the 36
    // slots and the fire's three stations.
    const int32_t target_id = station >= 0 ? kStationDragBase + station : slot;
    bool gathered = false;
    if (left_edge && !shift && target_id >= 0 && cells::holding(hand_)) {
        if (last_press_slot_ == target_id && hud_->now_ - last_press_time_ <= 0.35) {
            // `collect_all_matching` over the pack and the stations.
            const int32_t id = hand_.id;
            for (int32_t s = 0; s < clayout::kTotalSlots && hand_.count < kMaxStack; ++s) {
                const int32_t have = inv_slot_count(inventory, s);
                if (inv_slot_id(inventory, s) != id || have <= 0) continue;
                const int32_t take = std::min(have, kMaxStack - hand_.count);
                hand_.count += take;
                inv_store(inventory, s, have - take <= 0 ? 0 : id, have - take);
            }
            VoxelEngine::CampfireState* fire = open_fire();
            if (fire != nullptr) {
                for (int32_t st = 0; st < 3 && hand_.count < kMaxStack; ++st) {
                    VoxelEngine::CampfireSlot& camp =
                        st == 0 ? fire->input : st == 1 ? fire->fuel : fire->output;
                    if (camp.id != id || camp.count <= 0) continue;
                    const int32_t take = std::min(camp.count, kMaxStack - hand_.count);
                    hand_.count += take;
                    camp.count -= take;
                    if (camp.count <= 0) {
                        camp.id = 0;
                        camp.count = 0;
                    }
                }
            }
            gathered = true;
        }
        last_press_slot_ = target_id;
        last_press_time_ = hud_->now_;
    }

    if ((left_edge || right_edge) && !gathered) {
        const bool is_right = right_edge;
        if (station >= 0) {
            if (!is_right && station < 2 && shift) {
                campfire_shift_station(inventory, station);
            } else {
                campfire_station_click(station, is_right);
            }
            drag_.moves = 0;
            drag_.shift = left_edge && shift;
            drag_.button = is_right ? 2 : 1;
            // The output is a source, never a drag target: like the table's
            // output it does not arm one.
            drag_.last_slot = station == 2 ? -1 : kStationDragBase + station;
        } else if (slot >= 0) {
            if (!is_right && slot < VoxelEngine::Inventory::HOTBAR_SIZE) {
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
        } else {
            drag_.button = 0;
            drag_.last_slot = -1;
        }
    }

    // The drag's own branch, while the button it was pressed with is still
    // held: each new target the pointer enters re-runs that button's action.
    if (drag_.button != 0) {
        const int32_t drag_target =
            station >= 0 ? kStationDragBase + station : slot;
        const bool still_down = drag_.button == 2 ? right : select;
        if (still_down && drag_target != drag_.last_slot) {
            drag_.last_slot = drag_target;
            bool moved = false;
            if (drag_target >= kStationDragBase) {
                const int32_t st = drag_target - kStationDragBase;
                if (st < 2) {
                    VoxelEngine::CampfireState* fire = open_fire();
                    if (fire != nullptr) {
                        VoxelEngine::CampfireSlot& camp =
                            st == 0 ? fire->input : fire->fuel;
                        cells::Stack view = station_view(camp);
                        if (drag_.button == 2) {
                            moved = cells::holding(hand_) &&
                                    cells::place_one(view, hand_, kMaxStack);
                        } else if (cells::holding(hand_)) {
                            moved = cells::collect_from_cell(view, hand_, kMaxStack);
                        }
                        station_store(camp, view);
                    }
                }
            } else if (drag_target >= 0) {
                if (drag_.shift) {
                    moved = shift_move(inventory, drag_target, held_block) > 0;
                } else {
                    cells::Stack view{};
                    view.id = inv_slot_id(inventory, drag_target);
                    view.count = inv_slot_count(inventory, drag_target);
                    if (drag_.button == 2) {
                        moved = cells::place_one(view, hand_, kMaxStack);
                    } else if (cells::holding(hand_)) {
                        moved = cells::collect_from_cell(view, hand_, kMaxStack);
                    }
                    inv_store(inventory, drag_target, view.count > 0 ? view.id : 0,
                              view.count > 0 ? view.count : 0);
                }
            }
            if (moved) ++drag_.moves;
        }
        if (!select && !right) {
            if (drag_.moves > 0) {
                std::printf("[v1] campfire %s-drag: %d slot(s)\n",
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

} // namespace detail
} // namespace vk1
