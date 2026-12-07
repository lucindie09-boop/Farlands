// The native crafting table's canvas: the panel, the 36 inventory slots, the 3x3 grid and
// its preview, the hover recolours, the counts, the fallback box layout, and the geometry
// every hit test reads back. Moved one-for-one from
// scripts/crafting_table_menu.gd's `_draw` and its helpers.

#include "godot_bindings/crafting_table_menu.hpp"

#include "godot_bindings/block_textures.hpp"

#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

double CraftingTableMenu::ui_scale() const {
    if (ui_scale_node_ == nullptr) {
        return 2.0;
    }
    return static_cast<double>(ui_scale_node_->get("value"));
}

double CraftingTableMenu::centered_origin(double viewport_px, double panel_units) const {
    if (ui_scale_node_ != nullptr) {
        return ui_scale_node_->call("centered_origin", viewport_px, panel_units);
    }
    // The autoload's own rounding and snapping, for a probe that has no HUD: whole units,
    // centred, so the panel and every slot inside it stay on one grid.
    const double scale = 2.0;
    return std::floor((std::floor(viewport_px / scale) - panel_units) * 0.5) * scale;
}

Vector2 CraftingTableMenu::panel_origin() const {
    if (menu_texture_.is_null()) {
        return Vector2();
    }
    const double origin_x = centered_origin(get_size().x, menu_texture_->get_width());
    const double origin_y = centered_origin(get_size().y, menu_texture_->get_height());
    return Vector2(origin_x, origin_y);
}

Rect2 CraftingTableMenu::slot_screen_rect(int32_t slot, double texture_x,
                                          double texture_y) const {
    int32_t col = 0;
    double row_top_px = 0.0;
    if (slot < kHotbarSize) {
        col = slot;
        row_top_px = kHotbarTop;
    } else {
        const int32_t i = slot - kHotbarSize;
        col = i % 9;
        row_top_px = kMainGridTop + static_cast<int32_t>(i / 9.0) * kSlotPitch;
    }
    const double scale = ui_scale();
    const double x = texture_x + (kGridLeft + col * kSlotPitch) * scale;
    const double y = texture_y + row_top_px * scale;
    const double s = kSlotSizePx * scale;
    return Rect2(x, y, s, s);
}

Rect2 CraftingTableMenu::craft_slot_rect(int32_t cell, const Vector2& origin) const {
    // Screen-space rect for a crafting cell (0..8 inputs, 9 output).
    int32_t tx_x = 0;
    int32_t tx_y = 0;
    int32_t s = 0;
    if (cell < kCraftCells) {
        tx_x = kCraftGridTx[cell][0];
        tx_y = kCraftGridTx[cell][1];
        s = kSlotSizePx;
    } else {
        tx_x = kOutTxX;
        tx_y = kOutTxY;
        s = kOutSize;
    }
    const double scale = ui_scale();
    return Rect2(origin.x + tx_x * scale, origin.y + tx_y * scale, s * scale, s * scale);
}

Rect2 CraftingTableMenu::craft_grid_bounds(const Vector2& origin) const {
    // The box the 3x3 grid's own debris stays in: the nine input cells together.
    Rect2 box;
    for (int32_t i = 0; i < kCraftCells; ++i) {
        const Rect2 cell_rect = craft_slot_rect(i, origin);
        box = box.size == Vector2() ? cell_rect : box.merge(cell_rect);
    }
    return box;
}

int32_t CraftingTableMenu::slot_at_position(const Vector2& position) const {
    if (menu_texture_.is_null()) {
        return -1;
    }
    const Vector2 origin = panel_origin();
    for (int32_t i = 0; i < kTotalSlots; ++i) {
        if (slot_screen_rect(i, origin.x, origin.y).has_point(position)) {
            return i;
        }
    }
    return -1;
}

int32_t CraftingTableMenu::craft_slot_at_position(const Vector2& position) const {
    if (menu_texture_.is_null()) {
        return -1;
    }
    const Vector2 origin = panel_origin();
    for (int32_t i = 0; i <= kCraftCells; ++i) {
        if (craft_slot_rect(i, origin).has_point(position)) {
            return i;
        }
    }
    return -1;
}

void CraftingTableMenu::_draw() {
    if (player_ == nullptr) {
        return;
    }

    if (menu_texture_.is_valid()) {
        const double scale = ui_scale();
        const double scaled_width = menu_texture_->get_width() * scale;
        const double scaled_height = menu_texture_->get_height() * scale;
        const Vector2 origin = panel_origin();
        draw_texture_rect(menu_texture_,
                          Rect2(origin.x, origin.y, scaled_width, scaled_height), false);

        // Every real slot (hotbar + main inventory) through the shared geometry.
        for (int32_t i = 0; i < kTotalSlots; ++i) {
            const Rect2 rect = slot_screen_rect(i, origin.x, origin.y);
            draw_slot(rect.position.x, rect.position.y, rect.size.x, rect.size.y, i);
        }

        // The crafting grid's inputs, then the output preview.
        for (int32_t i = 0; i < kCraftCells; ++i) {
            const Rect2 crect = craft_slot_rect(i, origin);
            draw_craft_cell(crect.position.x, crect.position.y, crect.size.x, crect.size.y, i,
                            craft_ids_[static_cast<size_t>(i)],
                            craft_counts_[static_cast<size_t>(i)], craft_hover_texture_);
        }
        const Rect2 orect = craft_slot_rect(kOutCell, origin);
        draw_craft_cell(orect.position.x, orect.position.y, orect.size.x, orect.size.y, kOutCell,
                        craft_result_id_, craft_result_count_, out_hover_texture_);
    } else {
        draw_fallback_inventory();
    }

    // The spent icons' pixels sit over the menu they came off but UNDER the held stack:
    // the stack follows the cursor and is the thing being dragged.
    if (shards_.is_valid()) {
        shards_->call("draw", this);
    }

    if (is_holding()) {
        const Vector2 mouse = get_local_mouse_position();
        const double drag_size = kIconSizeUnits * ui_scale();
        const Rect2 box(mouse.x - drag_size * 0.5, mouse.y - drag_size * 0.5, drag_size,
                        drag_size);
        const Ref<Texture2D> art = BlockTextures::get_texture(held_block_id_);
        if (art.is_valid()) {
            draw_texture_rect(art, box, false);
        } else {
            draw_rect(box, get_block_color(held_block_id_));
        }
        if (held_count_ > 1) {
            draw_item_count(String::num_int64(held_count_), mouse.x + drag_size * 0.5,
                            mouse.y + drag_size * 0.5, drag_size);
        }
    }
}

void CraftingTableMenu::draw_slot(double x, double y, double width, double height,
                                 int32_t slot) {
    // Hover highlight: a pixel-copy of the slot box with only the #7e7d7d fill recoloured,
    // so the frame and bevel around the fill are left alone.
    if (hovered_slot_ == slot && hover_texture_.is_valid()) {
        draw_texture_rect(hover_texture_, Rect2(x, y, width, height), false);
    }

    const int32_t block_id = slot_block_id(slot);
    const int32_t count = slot_count(slot);
    if (block_id > 0 && count > 0) {
        draw_item_icon(block_id, count, x, y, width, height);
    }
}

void CraftingTableMenu::draw_craft_cell(double x, double y, double width, double height,
                                        int32_t cell, int32_t block_id, int32_t count,
                                        const Ref<Texture2D>& hover) {
    // The crafting cells have their own recoloured copies, keyed on their own fill base.
    if (hovered_craft_ == cell && hover.is_valid()) {
        draw_texture_rect(hover, Rect2(x, y, width, height), false);
    }

    // Icons stay at the normal slot-art size even in the larger output box, centred, so
    // the preview never dwarfs the inventory's icons; counts anchor to the icon's corner
    // rather than to the oversized cell's.
    if (block_id > 0 && count > 0) {
        const double icon_size = kIconSizeUnits * ui_scale();
        const double icon_x = x + (width - icon_size) / 2.0;
        const double icon_y = y + (height - icon_size) / 2.0;
        const Ref<Texture2D> art = BlockTextures::get_texture(block_id);
        if (art.is_valid()) {
            draw_texture_rect(art, Rect2(icon_x, icon_y, icon_size, icon_size), false);
        } else {
            draw_rect(Rect2(icon_x, icon_y, icon_size, icon_size), get_block_color(block_id));
        }
        if (count > 1) {
            draw_item_count(String::num_int64(count), icon_x + icon_size, icon_y + icon_size,
                            kSlotSizePx * ui_scale());
        }
    }
}

void CraftingTableMenu::draw_item_icon(int32_t block_id, int32_t count, double x, double y,
                                       double width, double height) {
    const double icon_size = kIconSizeUnits * ui_scale();
    const Rect2 box(x + (width - icon_size) / 2.0, y + (height - icon_size) / 2.0, icon_size,
                    icon_size);
    const Ref<Texture2D> art = BlockTextures::get_texture(block_id);
    if (art.is_valid()) {
        draw_texture_rect(art, box, false);
    } else {
        draw_rect(box, get_block_color(block_id));
    }
    if (count > 1) {
        draw_item_count(String::num_int64(count), x + width, y + height, width);
    }
}

void CraftingTableMenu::draw_fallback_inventory() {
    // The no-atlas layout: same slot maths, laid out as a centred 9-wide block of four
    // rows on the menu's own rectangle.
    const double slot_width = kSlotSize;
    const double slot_height = kSlotSize;
    const double slot_spacing = 4.0;
    const double hotbar_width =
        kHotbarSize * slot_width + (kHotbarSize - 1) * slot_spacing;
    const double inv_height = 4 * slot_height + 3 * slot_spacing;
    const double start_x = (get_size().x - hotbar_width) / 2.0;
    const double start_y = (get_size().y - inv_height) / 2.0;

    for (int32_t i = 0; i < kTotalSlots; ++i) {
        const int32_t row = static_cast<int32_t>(i / 9.0);
        const int32_t col = i % 9;
        draw_slot(start_x + col * (slot_width + slot_spacing),
                  start_y + row * (slot_height + slot_spacing), slot_width, slot_height, i);
    }
}

void CraftingTableMenu::draw_item_count(const String& text, double right_x, double bottom_y,
                                        double slot_size) {
    // draw_string positions the BASELINE at pos (not the text box's corner), and the
    // alignment is ignored when the width is -1, so the position is backed off by the
    // measured width and the font's descent to pin the glyphs inside the bottom-right
    // corner of the slot.
    const int32_t font_size = static_cast<int32_t>(std::llround(slot_size * 0.5));
    const double margin = std::max(1.0, ui_scale());
    if (font_.is_null()) {
        return;
    }
    const double text_width =
        font_->get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
    const double descent = font_->get_descent(font_size);
    const Vector2 pos(right_x - margin - text_width, bottom_y - margin - descent);
    const Vector2 shadow(margin, margin);
    draw_string(font_, pos + shadow, text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size,
                Color(0.09, 0.09, 0.09));
    draw_string(font_, pos, text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(1, 1, 1));
}

Color CraftingTableMenu::get_block_color(int32_t block_id) {
    // The fallback colours for when no texture is available.
    switch (block_id) {
        case 1: return Color(0.5, 0.5, 0.5);    // stone
        case 2: return Color(0.6, 0.4, 0.2);    // dirt
        case 3: return Color(0.2, 0.6, 0.2);    // grass
        case 4: return Color(0.8, 0.8, 0.7);    // sand
        case 5: return Color(0.4, 0.4, 0.5);    // water
        case 6: return Color(0.3, 0.3, 0.2);    // wood
        case 7: return Color(0.2, 0.5, 0.2);    // leaves
        case 8: return Color(0.4, 0.4, 0.4);    // gravel
        default: return Color(0.5, 0.5, 0.5);   // anything unlisted
    }
}
