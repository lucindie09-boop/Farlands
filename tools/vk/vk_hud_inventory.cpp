// The HUD's inventory screen: the panel, its 36 slots, the 2x2 crafting grid, the result
// that grid previews and the stack the cursor carries. The slot geometry is
// ui/inventory_layout.hpp, the click rules are ui/craft_cells.hpp and the recipes are the
// game's own book (core/crafting.hpp), so nothing here decides a rule of its own.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_hud_internal.hpp"

#include "core/block_types.hpp"
#include "ui/block_icon_art.hpp"
#include "ui/inventory_layout.hpp"
#include "ui/ui_scale.hpp"

#include <cstdint>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

using namespace hud_detail;

void Hud::draw_slot_contents(const VoxelEngine::InventorySlot& item, float x, float y,
                             float side, float icon_scale) {
    if (item.is_empty()) {
        return;
    }
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    const auto block = static_cast<VoxelEngine::BlockID>(item.block_id);
    // The top face is the picture a block is recognised by, which is the one the icon
    // shows, in the box every surface puts a slot's icon in.
    const int layer = registry.get_block(block).texture_indices[2];
    const VoxelEngine::IconBox box = VoxelEngine::icon_box(x, y, side, side, icon_scale);
    ui_.add_block_icon(static_cast<float>(box.x), static_cast<float>(box.y),
                       static_cast<float>(box.size), static_cast<uint8_t>(layer), UiColour{});
    if (item.count > 1) {
        const std::string count = std::to_string(item.count);
        const float text_scale = icon_scale * 0.5f;
        const float width =
            static_cast<float>(text_width(ui_.font(), count.c_str())) * text_scale;
        ui_.add_text(x + side - width - 2.0f * icon_scale, y + side - 9.0f * icon_scale, count,
                     kCountColour, text_scale);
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
                     float side, float icon_scale) {
    if (!farlands::ui::craft_cells::holding(stack)) {
        return;
    }
    VoxelEngine::InventorySlot item;
    item.block_id = stack.id;
    item.count = stack.count;
    draw_slot_contents(item, x, y, side, icon_scale);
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

void Hud::take_output() {
    const VoxelEngine::CraftingRecipe* recipe = preview_;
    if (recipe == nullptr) {
        return;
    }
    const int32_t result_id = static_cast<int32_t>(recipe->result.block_id);
    if (farlands::ui::craft_cells::holding(hand_) && hand_.id != result_id) {
        return;
    }
    if (hand_.count + recipe->result.count > kMaxStack) {
        return;
    }
    VoxelEngine::CraftCellState cells[4];
    craft_cells_state(cells);
    if (!VoxelEngine::consume_grid(*recipe, cells, 2)) {
        return;
    }
    for (int32_t i = 0; i < 4; ++i) {
        craft_[i].id = static_cast<int32_t>(cells[i].id);
        craft_[i].count = cells[i].count;
        if (cells[i].count <= 0) farlands::ui::craft_cells::clear(craft_[i]);
    }
    hand_.id = result_id;
    hand_.count += recipe->result.count;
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
        const float strip_width = (2.0f + 20.0f * 9.0f) * scale_;
        const float strip_x = (static_cast<float>(extent_.width) - strip_width) * 0.5f;
        const float strip_y = static_cast<float>(extent_.height) - 22.0f * scale_ -
                              8.0f * scale_;
        const float cx = strip_x + (1.0f + 20.0f * static_cast<float>(slot) + 10.0f) * scale_;
        const float cy = strip_y + (1.0f + 10.0f) * scale_;
        const VoxelEngine::BlockType& type = VoxelEngine::BlockRegistry::get_instance().get_block(
            static_cast<VoxelEngine::BlockID>(id));
        throw_icon(type.texture_indices[2], cx, cy, 16.0f * scale_, slot % 2 == 0 ? -1.0 : 1.0);
        std::printf("[v1] icon throw: layer %d from slot %d, %d piece(s) in the air\n",
                    type.texture_indices[2], slot, icon_throw_.count());
    }
    std::printf("[v1] drop: slot %d x%d (block %d)\n", slot, count, id);
    std::fflush(stdout);
}

void Hud::draw_inventory(VkExtent2D extent, const VoxelEngine::Inventory& inventory) {
    namespace layout = farlands::ui::inventory_layout;

    // A dim behind the panel so the world does not read through the slots.
    ui_.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                 static_cast<float>(extent.height), kDimColour);

    // The screen's vignette (`inventory_vignette.gdshader`): black at the outer band, full by
    // the edge. Four steps a side, because the HUD's batch draws flat quads and the shader's
    // smoothstep is what those steps approximate.
    const float screen_w = static_cast<float>(extent.width);
    const float screen_h = static_cast<float>(extent.height);
    const float band = (screen_w < screen_h ? screen_w : screen_h) * 0.05f;
    for (int32_t i = 0; i < 4; ++i) {
        const float t = static_cast<float>(i + 1) / 4.0f;
        const auto alpha = static_cast<uint8_t>(0.30f * t * t * 255.0f);
        const UiColour shade{0, 0, 0, alpha};
        const float inset = static_cast<float>(i) * band;
        ui_.add_rect(0.0f, inset, screen_w, band, shade);
        ui_.add_rect(0.0f, screen_h - inset - band, screen_w, band, shade);
        ui_.add_rect(inset, 0.0f, band, screen_h, shade);
        ui_.add_rect(screen_w - inset - band, 0.0f, band, screen_h, shade);
    }

    const float panel_w = kPanelUnitsW;
    const float panel_h = kPanelUnitsH;
    float panel_x = 0.0f;
    float panel_y = 0.0f;
    float ui_scale = 1.0f;
    panel_geometry(panel_x, panel_y, ui_scale);
    // The panel's drop shadow (`inventory_shadow.gdshader`): black under the box, falling off
    // over 20 px and shifted 4 px down. Six steps, each wider and fainter, so the halo is a
    // gradient rather than a frame.
    const float panel_px_w = panel_w * ui_scale;
    const float panel_px_h = panel_h * ui_scale;
    for (int32_t i = 6; i >= 1; --i) {
        const float grow = 20.0f * static_cast<float>(i) / 6.0f;
        ui_.add_rect(panel_x - grow, panel_y - grow + 4.0f, panel_px_w + 2.0f * grow,
                     panel_px_h + 2.0f * grow, UiColour{0, 0, 0, 14});
    }
    ui_.add_panel(panel_x, panel_y, panel_w * ui_scale, panel_h * ui_scale, 0.0f, 0.0f, 1.0f,
                  1.0f, UiColour{});

    // The hover sits under the icon: over the atlas the slot already drew, but a tint
    // is the only mark the screen needs for "this is the slot the cursor is on".
    if (hover_slot_ >= 0) {
        const layout::Rect hover = layout::slot_rect(hover_slot_, panel_x, panel_y, ui_scale);
        ui_.add_rect(static_cast<float>(hover.x), static_cast<float>(hover.y),
                     static_cast<float>(hover.w), static_cast<float>(hover.h), kHoverColour);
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
        if (slot == inventory.get_selected_slot()) {
            const float thin = ui_scale;
            ui_.add_rect(static_cast<float>(rect.x) - thin, static_cast<float>(rect.y) - thin,
                         static_cast<float>(rect.w) + 2.0f * thin, thin, kFrameColour);
            ui_.add_rect(static_cast<float>(rect.x) - thin,
                         static_cast<float>(rect.y + rect.h),
                         static_cast<float>(rect.w) + 2.0f * thin, thin, kFrameColour);
            ui_.add_rect(static_cast<float>(rect.x) - thin, static_cast<float>(rect.y), thin,
                         static_cast<float>(rect.h), kFrameColour);
            ui_.add_rect(static_cast<float>(rect.x + rect.w), static_cast<float>(rect.y), thin,
                         static_cast<float>(rect.h), kFrameColour);
        }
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

    // The heading, in the game's font, in the panel's empty band above the crafting
    // grid: the atlas has no title area, and the left of the panel is the helmet and the
    // character preview.
    const char* title = "Inventory";
    const float text_scale = ui_scale * 0.6f;
    const float title_x = panel_x + 118.0f * ui_scale;
    const float title_y = panel_y + 14.0f * ui_scale;
    ui_.add_text(title_x + text_scale, title_y + text_scale, title, kShadowColour, text_scale);
    ui_.add_text(title_x, title_y, title, kNameColour, text_scale);
}

} // namespace detail
} // namespace vk1
