#include "godot_bindings/inventory.hpp"

#include "godot_bindings/block_textures.hpp"

#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;
namespace inv = VoxelEngine::inventory;

namespace {

// The isometric render the icon renderer keeps for a block, or an invalid Ref where it has
// none: the slot then falls back to the block's own texture, then to a flat colour.
Ref<Texture2D> block_icon(Node* owner, int32_t block_id) {
    Node* const renderer = owner->get_node_or_null(inv::kIconRendererPath);
    if (renderer == nullptr) {
        return Ref<Texture2D>();
    }
    const Variant icon = renderer->call("get_block_icon", block_id);
    Object* const object = icon;
    if (object == nullptr) {
        return Ref<Texture2D>();
    }
    return Ref<Texture2D>(Object::cast_to<Texture2D>(object));
}

} // namespace

void Inventory::_draw() {
    if (player_controller_ == nullptr) {
        return;
    }
    if (inventory_texture_.is_valid()) {
        const double texture_width = inventory_texture_->get_width();
        const double texture_height = inventory_texture_->get_height();
        const double scale = ui_scale();
        const Vector2 viewport = get_size();
        const double texture_x = centered_origin(viewport.x, texture_width);
        const double texture_y = centered_origin(viewport.y, texture_height);
        update_shadow(Rect2(texture_x, texture_y, texture_width * scale,
                            texture_height * scale));
        draw_texture_rect(inventory_texture_,
                          Rect2(texture_x, texture_y, texture_width * scale,
                                texture_height * scale),
                          false);
        const Rect2 preview = preview_screen_rect(texture_x, texture_y);
        update_preview(preview);
        if (preview_texture_.is_valid()) {
            draw_texture_rect(preview_texture_, preview, false);
        }
        // All the real slots (hotbar + main inventory) through the shared geometry.
        for (int32_t i = 0; i < inv::kTotalSlots; ++i) {
            const Rect2 rect = slot_screen_rect(i, texture_x, texture_y);
            draw_slot(rect.position.x, rect.position.y, rect.size.x, rect.size.y, i,
                      i < inv::kHotbarSize);
        }
        // Crafting grid inputs and the output preview.
        for (int32_t i = 0; i < inv::kCraftCells; ++i) {
            const Rect2 rect = craft_slot_rect(i, Vector2(texture_x, texture_y));
            draw_craft_cell(rect.position.x, rect.position.y, rect.size.x, rect.size.y, i,
                            craft_ids_[static_cast<size_t>(i)],
                            craft_counts_[static_cast<size_t>(i)], craft_hover_texture_);
        }
        const Rect2 out_rect = craft_slot_rect(inv::kCraftOutput, Vector2(texture_x, texture_y));
        draw_craft_cell(out_rect.position.x, out_rect.position.y, out_rect.size.x, out_rect.size.y,
                        inv::kCraftOutput, craft_result_id_, craft_result_count_,
                        out_hover_texture_);
    } else {
        draw_fallback_inventory();
    }
    // The spent icons' pixels: over the panel they came off, but UNDER the held stack below.
    // The stack follows the cursor and is the thing being dragged, so debris painting over it
    // hides the very item the player is moving.
    if (shards_.is_valid()) {
        shards_->draw(this);
    }
    if (is_holding()) {
        const Vector2 mouse = get_local_mouse_position();
        const double drag_size = inv::kIconSizeUnits * ui_scale();
        Ref<Texture2D> icon = block_icon(this, held_block_id_);
        if (icon.is_null()) {
            icon = BlockTextures::get_texture(held_block_id_);
        }
        const Rect2 rect(mouse.x - drag_size / 2.0, mouse.y - drag_size / 2.0, drag_size,
                         drag_size);
        if (icon.is_valid()) {
            draw_texture_rect(icon, rect, false);
        } else {
            draw_rect(rect, block_color(held_block_id_));
        }
        if (held_count_ > 1) {
            draw_item_count(String::num_int64(held_count_), mouse.x + drag_size / 2.0,
                            mouse.y + drag_size / 2.0, drag_size);
        }
    }
}

void Inventory::draw_slot(double x, double y, double width, double height, int32_t slot_index,
                          bool is_hotbar) {
    const int32_t block_id = slot_block_id(slot_index);
    const int32_t count = slot_count(slot_index);
    // Hover highlight: a pixel copy of the slot box with only its fill recoloured, so the
    // frame and the bevel around the fill are left alone.
    if (hovered_slot_ == slot_index && hover_texture_.is_valid()) {
        draw_texture_rect(hover_texture_, Rect2(x, y, width, height), false);
    }
    if (block_id > 0 && count > 0) {
        const double icon_size = inv::kIconSizeUnits * ui_scale();
        const Rect2 rect(x + (width - icon_size) / 2.0, y + (height - icon_size) / 2.0,
                         icon_size, icon_size);
        Ref<Texture2D> icon = block_icon(this, block_id);
        if (icon.is_null()) {
            icon = BlockTextures::get_texture(block_id);
        }
        if (icon.is_valid()) {
            draw_texture_rect(icon, rect, false);
        } else {
            draw_rect(rect, block_color(block_id));
        }
        if (count > 1) {
            draw_item_count(String::num_int64(count), x + width, y + height, width);
        }
    }
}

void Inventory::draw_craft_cell(double x, double y, double width, double height, int32_t cell,
                                int32_t block_id, int32_t count,
                                const Ref<Texture2D>& hover) {
    // The crafting cells use their own pre-built recoloured copies, keyed on their own fill
    // colours.
    if (hovered_craft_ == cell && hover.is_valid()) {
        draw_texture_rect(hover, Rect2(x, y, width, height), false);
    }
    if (block_id > 0 && count > 0) {
        const double icon_size = inv::kIconSizeUnits * ui_scale();
        const Rect2 rect(x + (width - icon_size) / 2.0, y + (height - icon_size) / 2.0,
                         icon_size, icon_size);
        Ref<Texture2D> icon = block_icon(this, block_id);
        if (icon.is_null()) {
            icon = BlockTextures::get_texture(block_id);
        }
        if (icon.is_valid()) {
            draw_texture_rect(icon, rect, false);
        } else {
            draw_rect(rect, block_color(block_id));
        }
        if (count > 1) {
            draw_item_count(String::num_int64(count), x + width, y + height, width);
        }
    }
}

void Inventory::draw_fallback_inventory() {
    const double slot_width = inv::kSlotSize;
    const double slot_spacing = 4.0;
    const double hotbar_width =
        inv::kHotbarSize * slot_width + (inv::kHotbarSize - 1) * slot_spacing;
    const double inv_height = 4 * slot_width + 3 * slot_spacing;
    const double start_x = (get_size().x - hotbar_width) / 2.0;
    const double start_y = (get_size().y - inv_height) / 2.0;
    for (int32_t i = 0; i < inv::kTotalSlots; ++i) {
        const int32_t row = i / 9;
        const int32_t col = i % 9;
        const double slot_x = start_x + col * (slot_width + slot_spacing);
        const double slot_y = start_y + row * (slot_width + slot_spacing);
        draw_slot(slot_x, slot_y, slot_width, slot_width, i, i < inv::kHotbarSize);
    }
}

void Inventory::draw_item_count(const String& count_text, double right_x, double bottom_y,
                                double slot_size) {
    if (font_.is_null()) {
        return;
    }
    // draw_string positions the BASELINE at pos (not the text box corner), and horizontal
    // alignment is ignored when width is -1, so the position is backed off by the text's
    // measured width and the font descent to pin the glyphs inside the slot's bottom-right
    // corner.
    const int32_t font_size = static_cast<int32_t>(std::llround(slot_size * 0.5));
    // One unit of inset, so the label sits on the same grid as the slot it is on.
    const double margin = std::fmax(1.0, ui_scale());
    const double text_width =
        font_->get_string_size(count_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x;
    const double descent = font_->get_descent(font_size);
    const Vector2 pos(right_x - margin - text_width, bottom_y - margin - descent);
    const Vector2 shadow(margin, margin);
    draw_string(font_, pos + shadow, count_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size,
                Color(0.09, 0.09, 0.09));
    draw_string(font_, pos, count_text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(1, 1, 1, 1));
}

Color Inventory::block_color(int32_t block_id) {
    // Fallback colour mapping for when textures are not available.
    switch (block_id) {
    case 1:
        return Color(0.5, 0.5, 0.5); // Stone
    case 2:
        return Color(0.6, 0.4, 0.2); // Dirt
    case 3:
        return Color(0.2, 0.6, 0.2); // Grass
    case 4:
        return Color(0.8, 0.8, 0.7); // Sand
    case 5:
        return Color(0.4, 0.4, 0.5); // Water
    case 6:
        return Color(0.3, 0.3, 0.2); // Wood
    case 7:
        return Color(0.2, 0.5, 0.2); // Leaves
    case 8:
        return Color(0.4, 0.4, 0.4); // Gravel
    default:
        return Color(0.5, 0.5, 0.5);
    }
}
