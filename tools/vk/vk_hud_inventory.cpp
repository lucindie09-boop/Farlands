// The HUD's inventory screen: the panel, its 36 slots, the 2x2 crafting grid, the result
// that grid previews and the stack the cursor carries. The slot geometry is
// ui/inventory_layout.hpp, the click rules are ui/craft_cells.hpp and the recipes are the
// game's own book (core/crafting.hpp), so nothing here decides a rule of its own.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_hud_inventory_effects.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include "tools/vk/vk_item_art.hpp"
#include "ui/block_icon_art.hpp"
#include "ui/inventory_layout.hpp"
#include "ui/ui_scale.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

using namespace hud_detail;

void Hud::draw_slot_contents(const VoxelEngine::InventorySlot& item, float x, float y,
                             float side, float icon_scale, const CountAt* count_at,
                             float pop) {
    if (item.is_empty()) {
        return;
    }
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    const auto block = static_cast<VoxelEngine::BlockID>(item.block_id);
    // The box every surface puts a slot's icon in.
    VoxelEngine::IconBox box = VoxelEngine::icon_box(x, y, side, side, icon_scale);
    // A slot that has just received something swells about its centre and settles back onto
    // it, squared so the pop eases out (`Hotbar::_draw`'s `slot_pop_` rule). Only the icon
    // grows: the count keeps its corner.
    if (pop > 0.0f) {
        const double grow = 1.0 + hud_detail::kPopGrow * static_cast<double>(pop) *
                                       static_cast<double>(pop);
        const double cx = box.x + box.size * 0.5;
        const double cy = box.y + box.size * 0.5;
        box.size *= grow;
        box.x = cx - box.size * 0.5;
        box.y = cy - box.size * 0.5;
    }
    if (VoxelEngine::ItemRegistry::get_instance().is_item(block)) {
        // An item is a flat sprite, not a cube: its own PNG, on the item layers of the
        // world's array. A tool has no block shape to draw.
        const int32_t layer = item_art::layer_for_item_id(item.block_id);
        ui_.add_block_icon(static_cast<float>(box.x), static_cast<float>(box.y),
                           static_cast<float>(box.size),
                           static_cast<uint8_t>(layer > 0 ? layer : 0), UiColour{});
    } else {
        add_iso_icon(ui_, static_cast<float>(box.x), static_cast<float>(box.y),
                     static_cast<float>(box.size), registry.get_block(block));
    }
    if (item.count > 1) {
        // `draw_item_count`: one unit inside the corner, on a dark shadow a unit down and right.
        const CountAt at =
            count_at != nullptr ? *count_at : CountAt{x + side, y + side, side * 0.5f};
        const std::string count = std::to_string(item.count);
        const float text_scale = std::round(at.size) / hud_detail::kFontEmPixels;
        const float margin = std::max(1.0f, icon_scale);
        const float width =
            static_cast<float>(text_width(ui_.font(), count.c_str())) * text_scale;
        const float line = static_cast<float>(ui_.font().line_height) * text_scale;
        const float text_x = at.right - margin - width;
        const float text_y = at.bottom - margin - line;
        ui_.add_text(text_x + margin, text_y + margin, count, kDropShadowColour, text_scale);
        ui_.add_text(text_x, text_y, count, kCountColour, text_scale);
    }
}

void Hud::panel_geometry(float& x, float& y, float& scale) const {
    // 218 x 207 units of the panel's own atlas at the screen's scale, centred the way the
    // game's `UIScale::centered_origin` does, so every slot lands on a whole pixel.
    scale = scale_;
    x = farlands::ui::ui_scale::centered_origin(static_cast<float>(extent_.width),
                                                kPanelUnitsW, scale);
    y = farlands::ui::ui_scale::centered_origin(static_cast<float>(extent_.height),
                                                kPanelUnitsH, scale);
}

void Hud::draw_stack(const farlands::ui::craft_cells::Stack& stack, float x, float y,
                     float side, float icon_scale, const CountAt* count_at) {
    if (!farlands::ui::craft_cells::holding(stack)) {
        return;
    }
    VoxelEngine::InventorySlot item;
    item.block_id = stack.id;
    item.count = stack.count;
    draw_slot_contents(item, x, y, side, icon_scale, count_at);
}

void Hud::craft_cells_state(VoxelEngine::CraftCellState* out) const {
    for (int32_t i = 0; i < 4; ++i) {
        const bool filled = farlands::ui::craft_cells::holding(craft_[i]);
        out[i].id = filled ? static_cast<VoxelEngine::BlockID>(craft_[i].id)
                           : VoxelEngine::BlockIDs::AIR;
        out[i].count = filled ? craft_[i].count : 0;
    }
}

const VoxelEngine::CraftingRecipe* Hud::craft_preview() const {
    VoxelEngine::CraftCellState cells[4];
    craft_cells_state(cells);
    return VoxelEngine::match_grid(recipes_, cells, 2);
}

bool Hud::take_output() {
    const VoxelEngine::CraftingRecipe* recipe = preview_;
    if (recipe == nullptr) {
        return false;
    }
    const int32_t result_id = static_cast<int32_t>(recipe->result.block_id);
    if (farlands::ui::craft_cells::holding(hand_) && hand_.id != result_id) {
        return false;
    }
    if (hand_.count + recipe->result.count > kMaxStack) {
        return false;
    }
    VoxelEngine::CraftCellState cells[4];
    craft_cells_state(cells);
    if (!VoxelEngine::consume_grid(*recipe, cells, 2)) {
        return false;
    }
    for (int32_t i = 0; i < 4; ++i) {
        craft_[i].id = static_cast<int32_t>(cells[i].id);
        craft_[i].count = cells[i].count;
        if (cells[i].count <= 0) farlands::ui::craft_cells::clear(craft_[i]);
    }
    hand_.id = result_id;
    hand_.count += recipe->result.count;
    return true;
}

void Hud::click_slot(VoxelEngine::Inventory& inventory, int32_t slot, bool right,
                     int& held_block) {
    const bool hotbar = slot < VoxelEngine::Inventory::HOTBAR_SIZE;
    const VoxelEngine::InventorySlot& current =
        hotbar ? inventory.get_hotbar_slot(slot)
               : inventory.get_inventory_slot(slot - VoxelEngine::Inventory::HOTBAR_SIZE);
    farlands::ui::craft_cells::Stack cell{};
    cell.id = current.count > 0 ? current.block_id : 0;
    cell.count = current.count;
    if (right) {
        farlands::ui::craft_cells::right_click(cell, hand_, kMaxStack);
    } else {
        farlands::ui::craft_cells::left_click(cell, hand_, kMaxStack);
    }
    const int32_t id = cell.count > 0 ? cell.id : 0;
    const int32_t count = cell.count > 0 ? cell.count : 0;
    if (hotbar) {
        inventory.set_hotbar_slot(slot, id, count);
    } else {
        inventory.set_inventory_slot(slot - VoxelEngine::Inventory::HOTBAR_SIZE, id, count);
    }
    held_block = static_cast<int>(inventory.get_selected_block());
}

void Hud::request_drop(VoxelEngine::Inventory& inventory, int32_t slot, bool whole) {
    if (slot < 0) {
        return;
    }
    const bool hotbar = slot < VoxelEngine::Inventory::HOTBAR_SIZE;
    if (!hotbar && slot >= VoxelEngine::Inventory::HOTBAR_SIZE +
                               VoxelEngine::Inventory::INVENTORY_SIZE) {
        return;
    }
    const int32_t pack_slot = hotbar ? slot : slot - VoxelEngine::Inventory::HOTBAR_SIZE;
    const VoxelEngine::InventorySlot& current =
        hotbar ? inventory.get_hotbar_slot(pack_slot)
               : inventory.get_inventory_slot(pack_slot);
    if (current.is_empty()) {
        return;
    }
    // Read the block and count before the write: the slot reference aliases the array
    // being written.
    const int32_t id = current.block_id;
    const int32_t have = current.count;
    const int32_t count = whole ? have : 1;
    if (hotbar) {
        inventory.set_hotbar_slot(pack_slot, id, have - count);
    } else {
        inventory.set_inventory_slot(pack_slot, id, have - count);
    }
    drop_request_.any = true;
    drop_request_.block_id = id;
    drop_request_.slot = slot;
    drop_request_.count = count;
    // The icon leaves the slot it came from, as the game's hotbar throws it. The pack's slots
    // are on a panel the throw would have to cross; a bar slot is the one a press drops from.
    if (hotbar && id > 0) {
        float strip_x = 0.0f;
        float strip_y = 0.0f;
        hotbar_origin(strip_x, strip_y);
        const float cx = strip_x + (1.0f + 20.0f * static_cast<float>(slot) + 10.0f) * scale_;
        const float cy = strip_y + (1.0f + 10.0f) * scale_;
        throw_icon(id, cx, cy, 16.0f * scale_, slot % 2 == 0 ? -1.0 : 1.0);
        std::printf("[v1] icon throw: block %d from slot %d, %d piece(s) in the air\n", id, slot,
                    icon_throw_.count());
    }
    std::printf("[v1] drop: slot %d x%d (block %d)\n", slot, count, id);
    std::fflush(stdout);
}

namespace {

// A screen slot's id and count: 0..8 is the bar, the rest the pack.
int32_t inv_slot_id(const VoxelEngine::Inventory& inventory, int32_t slot) {
    const int32_t hotbar = VoxelEngine::Inventory::HOTBAR_SIZE;
    const VoxelEngine::InventorySlot& s =
        slot < hotbar ? inventory.get_hotbar_slot(slot)
                      : inventory.get_inventory_slot(slot - hotbar);
    return s.count > 0 ? static_cast<int32_t>(s.block_id) : 0;
}

int32_t inv_slot_count(const VoxelEngine::Inventory& inventory, int32_t slot) {
    const int32_t hotbar = VoxelEngine::Inventory::HOTBAR_SIZE;
    const VoxelEngine::InventorySlot& s =
        slot < hotbar ? inventory.get_hotbar_slot(slot)
                      : inventory.get_inventory_slot(slot - hotbar);
    return s.count > 0 ? s.count : 0;
}

void inv_store(VoxelEngine::Inventory& inventory, int32_t slot, int32_t id, int32_t count) {
    const int32_t hotbar = VoxelEngine::Inventory::HOTBAR_SIZE;
    if (slot < hotbar) {
        inventory.set_hotbar_slot(slot, id, count);
    } else {
        inventory.set_inventory_slot(slot - hotbar, id, count);
    }
}

// `quick_transfer_to_zone`: same-block stacks first, then the first empty slot, in the target
// range. Returns how many items the range took.
int32_t inv_zone_add(VoxelEngine::Inventory& inventory, int32_t id, int32_t want,
                     bool to_hotbar) {
    const int32_t hotbar = VoxelEngine::Inventory::HOTBAR_SIZE;
    const int32_t first = to_hotbar ? 0 : hotbar;
    const int32_t last = to_hotbar ? hotbar : hotbar + VoxelEngine::Inventory::INVENTORY_SIZE;
    int32_t moved = 0;
    int32_t left = want;
    for (int32_t slot = first; slot < last && left > 0; ++slot) {
        const int32_t have = inv_slot_count(inventory, slot);
        if (inv_slot_id(inventory, slot) == id && have < hud_detail::kMaxStack) {
            const int32_t add = std::min(left, hud_detail::kMaxStack - have);
            inv_store(inventory, slot, id, have + add);
            moved += add;
            left -= add;
        }
    }
    if (left > 0) {
        for (int32_t slot = first; slot < last && left > 0; ++slot) {
            if (inv_slot_id(inventory, slot) == 0) {
                inv_store(inventory, slot, id, left);
                moved += left;
                left = 0;
            }
        }
    }
    return moved;
}

} // namespace

void Hud::collect_matching(VoxelEngine::Inventory& inventory, int& held_block) {
    if (!farlands::ui::craft_cells::holding(hand_)) {
        return;
    }
    const int32_t id = hand_.id;
    int32_t moved = 0;
    // The 36 slots, then the grid: the game's `collect_all_matching` sweeps both.
    for (int32_t slot = 0;
         slot < VoxelEngine::Inventory::HOTBAR_SIZE + VoxelEngine::Inventory::INVENTORY_SIZE;
         ++slot) {
        if (hand_.count >= kMaxStack) break;
        const int32_t have = inv_slot_count(inventory, slot);
        if (id <= 0 || inv_slot_id(inventory, slot) != id || have <= 0) continue;
        const int32_t take = std::min(have, kMaxStack - hand_.count);
        hand_.count += take;
        inv_store(inventory, slot, have - take <= 0 ? 0 : id, have - take);
        moved += take;
    }
    for (int32_t cell = 0; cell < 4; ++cell) {
        if (hand_.count >= kMaxStack) break;
        farlands::ui::craft_cells::Stack& slot = craft_[cell];
        if (slot.count <= 0 || slot.id != id) continue;
        const int32_t take = std::min(static_cast<int32_t>(slot.count),
                                      kMaxStack - hand_.count);
        hand_.count += take;
        slot.count -= take;
        moved += take;
        if (slot.count <= 0) farlands::ui::craft_cells::clear(slot);
    }
    held_block = static_cast<int>(inventory.get_selected_block());
    std::printf("[v1] double-click: %d of block %d gathered, the hand holds %d\n", moved, id,
                hand_.count);
    std::fflush(stdout);
}

void Hud::wheel_move(VoxelEngine::Inventory& inventory, int32_t slot, bool out) {
    const int32_t hotbar = VoxelEngine::Inventory::HOTBAR_SIZE;
    const int32_t id = inv_slot_id(inventory, slot);
    const int32_t count = inv_slot_count(inventory, slot);
    if (out) {
        // Down pushes one item from the hovered slot to the other range.
        if (id <= 0 || count <= 0) return;
        const int32_t moved = inv_zone_add(inventory, id, 1, slot >= hotbar);
        if (moved > 0) {
            inv_store(inventory, slot, count - moved <= 0 ? 0 : id, count - moved);
        }
    } else {
        // Up pulls one item of the same block in from the other range.
        if (id <= 0 || count >= kMaxStack) return;
        const int32_t first = slot >= hotbar ? 0 : hotbar;
        const int32_t last = slot >= hotbar ? hotbar
                                            : hotbar + VoxelEngine::Inventory::INVENTORY_SIZE;
        for (int32_t other = first; other < last; ++other) {
            const int32_t have = inv_slot_count(inventory, other);
            if (inv_slot_id(inventory, other) != id || have <= 0) continue;
            inv_store(inventory, other, have - 1 <= 0 ? 0 : id, have - 1);
            inv_store(inventory, slot, id, count + 1);
            break;
        }
    }
    std::printf("[v1] wheel: slot %d %s, now %d of block %d\n", slot, out ? "out" : "in",
                inv_slot_count(inventory, slot), inv_slot_id(inventory, slot));
    std::fflush(stdout);
}

void Hud::wheel_craft(int32_t cell, bool out) {
    farlands::ui::craft_cells::Stack& slot = craft_[cell];
    if (out) {
        // Down puts one item of the hand into the cell; with nothing in the hand it takes one
        // out, which is the other half of the same gesture.
        if (farlands::ui::craft_cells::holding(hand_)) {
            farlands::ui::craft_cells::right_click(slot, hand_, kMaxStack);
        } else if (slot.count > 0) {
            hand_.id = slot.id;
            hand_.count = 1;
            slot.count -= 1;
            if (slot.count <= 0) farlands::ui::craft_cells::clear(slot);
        }
    } else if (slot.count > 0 && hand_.count < kMaxStack &&
               (!farlands::ui::craft_cells::holding(hand_) || hand_.id == slot.id)) {
        hand_.id = slot.id;
        hand_.count += 1;
        slot.count -= 1;
        if (slot.count <= 0) farlands::ui::craft_cells::clear(slot);
    }
    std::printf("[v1] wheel: cell %d %s, cell %d, hand %d\n", cell, out ? "in" : "out",
                slot.count, hand_.count);
    std::fflush(stdout);
}

void Hud::draw_inventory(VkExtent2D extent, const VoxelEngine::Inventory& inventory) {
    namespace layout = farlands::ui::inventory_layout;

    // The three marks behind the panel, in the game's own order: the 0.35 scrim over the whole
    // frame, the edge vignette over that, then the panel's drop shadow, then the panel itself
    // (`Inventory::build_overlays` inserts its three just before the screen).
    ui_.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                 static_cast<float>(extent.height), kDimColour);
    add_screen_vignette(ui_, extent);

    float panel_x = 0.0f;
    float panel_y = 0.0f;
    float ui_scale = 1.0f;
    panel_geometry(panel_x, panel_y, ui_scale);
    const float panel_px_w = kPanelUnitsW * ui_scale;
    const float panel_px_h = kPanelUnitsH * ui_scale;
    add_inventory_shadow(ui_, panel_x, panel_y, panel_px_w, panel_px_h, ui_scale);
    ui_.add_panel(panel_x, panel_y, panel_px_w, panel_px_h, 0.0f, 0.0f, 1.0f, 1.0f, UiColour{});

    // The hover sits under the icon: the slot's own art with its fill lightened.
    const auto lit = [this](const layout::Rect& rect, const GuiSprite& sprite) {
        ui_.add_gui(static_cast<float>(rect.x), static_cast<float>(rect.y),
                    static_cast<float>(rect.w), static_cast<float>(rect.h), sprite.u0,
                    sprite.v0, sprite.u1, sprite.v1, UiColour{});
    };
    if (hover_slot_ >= 0) {
        lit(layout::slot_rect(hover_slot_, panel_x, panel_y, ui_scale), ui_.art_slot_hover());
    }
    const int32_t hover_craft =
        pointer_known_ ? layout::craft_slot_at(cursor_x_, cursor_y_, panel_x, panel_y, ui_scale)
                       : -1;
    if (hover_craft >= 0) {
        lit(layout::craft_rect(hover_craft, panel_x, panel_y, ui_scale),
            hover_craft < layout::kCraftCells ? ui_.art_craft_hover() : ui_.art_out_hover());
    }

    // The 36 slots in the atlas's own order: the hotbar is its first row, the pack
    // the three rows below, so slot < 9 is the bar and the rest is the pack.
    for (int32_t slot = 0; slot < layout::kTotalSlots; ++slot) {
        const layout::Rect rect = layout::slot_rect(slot, panel_x, panel_y, ui_scale);
        const VoxelEngine::InventorySlot& item =
            slot < layout::kHotbarSize ? inventory.get_hotbar_slot(slot)
                                       : inventory.get_inventory_slot(slot - layout::kHotbarSize);
        draw_slot_contents(item, static_cast<float>(rect.x), static_cast<float>(rect.y),
                           static_cast<float>(rect.w), ui_scale);
    }

    // The crafting grid: the four inputs, then the result the game's recipe book makes
    // from them, then the stack the cursor carries.
    preview_ = craft_preview();
    for (int32_t i = 0; i < layout::kCraftCells; ++i) {
        const layout::Rect cell = layout::craft_rect(i, panel_x, panel_y, ui_scale);
        draw_stack(craft_[i], static_cast<float>(cell.x), static_cast<float>(cell.y),
                   static_cast<float>(cell.w), ui_scale);
    }
    if (preview_ != nullptr) {
        const layout::Rect out =
            layout::craft_rect(layout::kCraftOutput, panel_x, panel_y, ui_scale);
        farlands::ui::craft_cells::Stack result{};
        result.id = static_cast<int32_t>(preview_->result.block_id);
        result.count = preview_->result.count;
        draw_stack(result, static_cast<float>(out.x), static_cast<float>(out.y),
                   static_cast<float>(out.w), ui_scale);
    }
    if (farlands::ui::craft_cells::holding(hand_)) {
        const float side = 16.0f * ui_scale;
        draw_stack(hand_, cursor_x_ - side * 0.5f, cursor_y_ - side * 0.5f, side, ui_scale);
    }
}

} // namespace detail
} // namespace vk1
