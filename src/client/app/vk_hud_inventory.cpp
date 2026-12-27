// The HUD's inventory screen drawing: the panel, its 36 slots, the 2x2 crafting grid,
// the result that grid previews and the stack the cursor carries. The slot geometry is
// `ui/inventory_layout.hpp`; `vk_hud_inventory_ops.cpp` owns the clicks, drops, gathers,
// wheel transfers and craft take.

#include "src/client/app/vk_hud.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_hud_inventory_effects.hpp"
#include "src/client/makers/vk_skin.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include "src/client/base/vk_item_art.hpp"
#include "ui/block_icon_art.hpp"
#include "ui/inventory_layout.hpp"
#include "ui/ui_scale.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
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
    // it, squared so the pop eases out. Only the icon grows: the count keeps its corner.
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
        // The count's corner: one unit inside the box, on a dark shadow a unit down and right.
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

void Hud::draw_stack(const farlands::ui::craft_cells::Stack& stack, float x, float y,
                     float side, float icon_scale, const CountAt* count_at) {
    if (!farlands::ui::craft_cells::holding(stack)) {
        return;
    }
    VoxelEngine::InventorySlot item;
    item.block_id = static_cast<VoxelEngine::BlockID>(stack.id);
    item.count = stack.count;
    draw_slot_contents(item, x, y, side, icon_scale, count_at);
}

void HudScreens::draw_inventory(VkExtent2D extent, const VoxelEngine::Inventory& inventory) {
    namespace layout = farlands::ui::inventory_layout;
    UiRenderer& ui = hud_->ui_;

    // The three marks behind the panel, in draw order: the 0.35 scrim over the whole frame,
    // the edge vignette over that, the panel's drop shadow, then the panel itself.
    ui.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                static_cast<float>(extent.height), kDimColour);
    add_screen_vignette(ui, extent);

    float panel_x = 0.0f;
    float panel_y = 0.0f;
    float ui_scale = 1.0f;
    hud_detail::inventory_panel_geometry(hud_->extent_, hud_->scale_, panel_x, panel_y,
                                         ui_scale);
    const float panel_px_w = kPanelUnitsW * ui_scale;
    const float panel_px_h = kPanelUnitsH * ui_scale;
    add_inventory_shadow(ui, panel_x, panel_y, panel_px_w, panel_px_h, ui_scale);
    ui.add_panel(panel_x, panel_y, panel_px_w, panel_px_h, 0.0f, 0.0f, 1.0f, 1.0f, UiColour{});

    // The black field in the panel's art holds the player view, under the slots and the
    // dragged stack: the same figure, orthographic, turned toward the cursor by the
    // preview's own yaw and pitch numbers. No pointer keeps it square on.
    if (hud_->preview_skin_ != nullptr && !hud_->preview_skin_->empty()) {
        const float fx = panel_x + static_cast<float>(layout::kPreviewTx) * ui_scale;
        const float fy = panel_y + static_cast<float>(layout::kPreviewTy) * ui_scale;
        const float fw = static_cast<float>(layout::kPreviewTw) * ui_scale;
        const float fh = static_cast<float>(layout::kPreviewTh) * ui_scale;
        float turn = 0.0f, look_yaw = 0.0f, look_pitch = 0.0f;
        if (hud_->pointer_.known) {
            const float reference = static_cast<float>(layout::kPreviewMouseRef) * ui_scale;
            const float ox = cursor_x_ - (fx + fw * 0.5f);
            const float oy = cursor_y_ - (fy + fh * 0.5f);
            turn = std::atan(ox / reference) * static_cast<float>(layout::kPreviewBodyTurn);
            look_yaw = turn;
            look_pitch =
                std::atan(oy / reference) * static_cast<float>(layout::kPreviewHeadPitch);
        }
        draw_inventory_preview(ui, *hud_->preview_skin_, fx, fy, fw, fh, turn, look_yaw,
                               look_pitch);
    }

    // The hover sits under the icon: the slot's own art with its fill lightened.
    const auto lit = [&ui](const layout::Rect& rect, const GuiSprite& sprite) {
        ui.add_gui(static_cast<float>(rect.x), static_cast<float>(rect.y),
                   static_cast<float>(rect.w), static_cast<float>(rect.h), sprite.u0,
                   sprite.v0, sprite.u1, sprite.v1, UiColour{});
    };
    if (hud_->pointer_.hover_slot >= 0) {
        lit(layout::slot_rect(hud_->pointer_.hover_slot, panel_x, panel_y, ui_scale),
            ui.art_slot_hover());
    }
    const int32_t hover_craft =
        hud_->pointer_.known
            ? layout::craft_slot_at(cursor_x_, cursor_y_, panel_x, panel_y, ui_scale)
            : -1;
    if (hover_craft >= 0) {
        lit(layout::craft_rect(hover_craft, panel_x, panel_y, ui_scale),
            hover_craft < layout::kCraftCells ? ui.art_craft_hover() : ui.art_out_hover());
    }

    // The 36 slots in the atlas's own order: the hotbar is its first row, the pack
    // the three rows below, so slot < 9 is the bar and the rest is the pack.
    for (int32_t slot = 0; slot < layout::kTotalSlots; ++slot) {
        const layout::Rect rect = layout::slot_rect(slot, panel_x, panel_y, ui_scale);
        const VoxelEngine::InventorySlot& item =
            slot < layout::kHotbarSize ? inventory.get_hotbar_slot(slot)
                                       : inventory.get_inventory_slot(slot - layout::kHotbarSize);
        hud_->draw_slot_contents(item, static_cast<float>(rect.x), static_cast<float>(rect.y),
                                 static_cast<float>(rect.w), ui_scale);
    }

    // The crafting grid: the four inputs, then the result the recipe book makes from
    // them, then the stack the cursor carries.
    preview_ = craft_preview();
    for (int32_t i = 0; i < layout::kCraftCells; ++i) {
        const layout::Rect cell = layout::craft_rect(i, panel_x, panel_y, ui_scale);
        hud_->draw_stack(craft_[i], static_cast<float>(cell.x), static_cast<float>(cell.y),
                         static_cast<float>(cell.w), ui_scale);
    }
    if (preview_ != nullptr) {
        const layout::Rect out =
            layout::craft_rect(layout::kCraftOutput, panel_x, panel_y, ui_scale);
        farlands::ui::craft_cells::Stack result{};
        result.id = static_cast<int32_t>(preview_->result.block_id);
        result.count = preview_->result.count;
        hud_->draw_stack(result, static_cast<float>(out.x), static_cast<float>(out.y),
                         static_cast<float>(out.w), ui_scale);
    }
    if (farlands::ui::craft_cells::holding(hand_)) {
        const float side = 16.0f * ui_scale;
        hud_->draw_stack(hand_, cursor_x_ - side * 0.5f, cursor_y_ - side * 0.5f, side, ui_scale);
    }
}

void Hud::announce_held(const VoxelEngine::Inventory& inventory) {
    // The hotbar's rule: a new selection says its name, and so does something different
    // arriving in the selected slot. The slot the run starts on does not introduce itself.
    const int32_t slot = inventory.get_selected_slot();
    const auto block = static_cast<int32_t>(inventory.get_selected_block());
    if (pop_.quiet_slot == slot && pop_.quiet_block == block) {
        // A swap's own change is taken quietly: the name the slot had keeps fading instead
        // of restarting for the item that replaced it.
        held_name_.slot = slot;
        held_name_.block = block;
        return;
    }
    if (held_name_.slot >= 0 && (slot != held_name_.slot || block != held_name_.block)) {
        held_name_.at = now_;
    }
    held_name_.slot = slot;
    held_name_.block = block;
}

void Hud::note_hotbar_slots(const VoxelEngine::Inventory& inventory) {
    // The pop's decay: the fraction counts down over kPopTimeSeconds, stepped by the
    // frame's dt on the window's clock.
    const bool first = pop_.clock < -1e8;
    const double dt = first ? 0.0 : now_ - pop_.clock;
    pop_.clock = now_;
    for (float& pop : pop_.frac) {
        if (pop > 0.0f) {
            pop = static_cast<float>(
                std::max(0.0, static_cast<double>(pop) - dt / hud_detail::kPopTimeSeconds));
        }
    }
    // The quiet-slot ask is read once and cleared, whatever the diff below finds.
    const int32_t quiet_slot = pop_.quiet_slot;
    pop_.quiet_slot = -1;
    pop_.quiet_block = -1;
    // The slot diff: more of a stack than there was is an ARRIVAL, which pops the icon;
    // the selected slot's restock says its name again. The first look at the bar is a
    // seed, not an arrival -- a loaded inventory does not introduce itself.
    const int32_t selected = inventory.get_selected_slot();
    for (int32_t i = 0; i < VoxelEngine::Inventory::HOTBAR_SIZE; ++i) {
        const VoxelEngine::InventorySlot& slot = inventory.get_hotbar_slot(i);
        const int32_t id = static_cast<int32_t>(slot.block_id);
        const int32_t count = slot.count;
        if (id == pop_.ids[static_cast<size_t>(i)] &&
            count == pop_.counts[static_cast<size_t>(i)]) {
            continue;
        }
        if (i == quiet_slot) {
            // The swap's own slot: the new id and count are taken, the pop and the name are not.
            pop_.ids[static_cast<size_t>(i)] = id;
            pop_.counts[static_cast<size_t>(i)] = count;
            continue;
        }
        if (!first) {
            if (count > pop_.counts[static_cast<size_t>(i)] &&
                pop_.counts[static_cast<size_t>(i)] >= 0) {
                pop_.frac[static_cast<size_t>(i)] = 1.0f;
            }
            if (i == selected && pop_.counts[static_cast<size_t>(i)] >= 0 && count > 0 &&
                (id != pop_.ids[static_cast<size_t>(i)] ||
                 pop_.counts[static_cast<size_t>(i)] <= 0)) {
                held_name_.at = now_;
            }
        }
        pop_.ids[static_cast<size_t>(i)] = id;
        pop_.counts[static_cast<size_t>(i)] = count;
    }
}

} // namespace detail
} // namespace vk1
