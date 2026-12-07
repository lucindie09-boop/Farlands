#include "godot_bindings/inventory.hpp"

#include "godot_bindings/block_icon_art.hpp"

#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;
namespace inv = VoxelEngine::inventory;

int32_t Inventory::slot_block_id(int32_t slot) const {
    if (player_controller_ == nullptr) {
        return 0;
    }
    if (slot < inv::kHotbarSize) {
        return static_cast<int32_t>(player_controller_->call("get_hotbar_slot_block_id", slot));
    }
    return static_cast<int32_t>(
        player_controller_->call("get_inventory_slot_block_id", slot - inv::kHotbarSize));
}

int32_t Inventory::slot_count(int32_t slot) const {
    if (player_controller_ == nullptr) {
        return 0;
    }
    if (slot < inv::kHotbarSize) {
        return static_cast<int32_t>(player_controller_->call("get_hotbar_slot_count", slot));
    }
    return static_cast<int32_t>(
        player_controller_->call("get_inventory_slot_count", slot - inv::kHotbarSize));
}

void Inventory::set_slot(int32_t slot, int32_t block_id, int32_t count) {
    if (player_controller_ == nullptr) {
        return;
    }
    if (slot < inv::kHotbarSize) {
        player_controller_->call("set_hotbar_slot", slot, block_id, count);
        return;
    }
    player_controller_->call("set_inventory_slot", slot - inv::kHotbarSize, block_id, count);
}

bool Inventory::is_hotbar_slot(int32_t slot) {
    return slot < inv::kHotbarSize;
}

bool Inventory::is_fill_pixel(const Color& px, const Color& base, double tolerance) {
    return std::abs(px.r - base.r) <= tolerance && std::abs(px.g - base.g) <= tolerance &&
           std::abs(px.b - base.b) <= tolerance;
}

// Recolour a slot-sized pixel copy of the real art: only pixels matching the base fill colour
// become the highlight, leaving the frame and the bevel ring outside the box untouched.
Ref<Texture2D> Inventory::build_hover_texture(int32_t tx_x, int32_t tx_y, int32_t w, int32_t h,
                                              const Color& base) const {
    if (inventory_texture_.is_null()) {
        return Ref<Texture2D>();
    }
    const Ref<Image> source = inventory_texture_->get_image();
    if (source.is_null()) {
        return Ref<Texture2D>();
    }
    Ref<Image> out = Image::create(w, h, false, Image::FORMAT_RGBA8);
    for (int32_t y = 0; y < h; ++y) {
        for (int32_t x = 0; x < w; ++x) {
            const Color px = source->get_pixel(tx_x + x, tx_y + y);
            out->set_pixel(x, y, is_fill_pixel(px, base, inv::kFillTolerance)
                                     ? inv::fill_highlight()
                                     : px);
        }
    }
    return ImageTexture::create_from_image(out);
}

Rect2 Inventory::slot_screen_rect(int32_t slot, double texture_x, double texture_y) const {
    int32_t col = 0;
    double row_top_px = 0.0;
    if (slot < inv::kHotbarSize) {
        col = slot;
        row_top_px = inv::kHotbarTop;
    } else {
        const int32_t i = slot - inv::kHotbarSize;
        col = i % 9;
        row_top_px = inv::kMainGridTop + static_cast<double>(i / 9) * inv::kSlotPitch;
    }
    const double scale = ui_scale();
    const double x = texture_x + (inv::kGridLeft + col * inv::kSlotPitch) * scale;
    const double y = texture_y + row_top_px * scale;
    const double s = inv::kSlotSizePx * scale;
    return Rect2(x, y, s, s);
}

// Screen-space rect for a crafting cell (0..3 inputs, 4 output).
Rect2 Inventory::craft_slot_rect(int32_t cell, const Vector2& origin) const {
    Vector2i tx;
    int32_t s = 0;
    if (cell < inv::kCraftCells) {
        tx = inv::craft_grid_tx(cell);
        s = static_cast<int32_t>(inv::kSlotSizePx);
    } else {
        tx = Vector2i(inv::kCraftOutX, inv::kCraftOutY);
        s = inv::kCraftOutSize;
    }
    const double scale = ui_scale();
    return Rect2(origin.x + tx.x * scale, origin.y + tx.y * scale, s * scale, s * scale);
}

int32_t Inventory::slot_at_position(const Vector2& pos) const {
    if (inventory_texture_.is_null()) {
        return -1;
    }
    const double texture_x = centered_origin(get_size().x, inventory_texture_->get_width());
    const double texture_y = centered_origin(get_size().y, inventory_texture_->get_height());
    for (int32_t i = 0; i < inv::kTotalSlots; ++i) {
        if (slot_screen_rect(i, texture_x, texture_y).has_point(pos)) {
            return i;
        }
    }
    return -1;
}

int32_t Inventory::craft_slot_at_position(const Vector2& pos) const {
    if (inventory_texture_.is_null()) {
        return -1;
    }
    const double texture_x = centered_origin(get_size().x, inventory_texture_->get_width());
    const double texture_y = centered_origin(get_size().y, inventory_texture_->get_height());
    for (int32_t i = 0; i < inv::kCraftOutput + 1; ++i) {
        if (craft_slot_rect(i, Vector2(texture_x, texture_y)).has_point(pos)) {
            return i;
        }
    }
    return -1;
}

// Every slot's contents, and any slot whose stack has just gone empty throws the icon it was
// drawn as, from the box it was drawn in. `spend` is false where the screen is only catching
// up (it was shut while the item was spent): then the counts are remembered without a burst.
bool Inventory::track_slots(bool spend) {
    bool changed = false;
    for (int32_t i = 0; i < inv::kTotalSlots; ++i) {
        const int32_t block_id = slot_block_id(i);
        const int32_t count = slot_count(i);
        if (block_id != seen_ids_[static_cast<size_t>(i)] ||
            count != seen_counts_[static_cast<size_t>(i)]) {
            if (spend && seen_counts_[static_cast<size_t>(i)] > 0 && count == 0 &&
                seen_ids_[static_cast<size_t>(i)] > 0) {
                spend_slot(i, seen_ids_[static_cast<size_t>(i)]);
            }
            seen_ids_[static_cast<size_t>(i)] = block_id;
            seen_counts_[static_cast<size_t>(i)] = count;
            changed = true;
        }
    }
    return changed;
}

// Throw `block_id`'s icon from the box `slot` draws it in.
void Inventory::spend_slot(int32_t slot, int32_t block_id) {
    if (inventory_texture_.is_null()) {
        return;
    }
    const Dictionary pixels = BlockIconArt::pixels(block_id);
    const PackedByteArray mask = pixels.get("mask", PackedByteArray());
    if (mask.is_empty()) {
        return;
    }
    const double scale = ui_scale();
    const Vector2 origin(centered_origin(get_size().x, inventory_texture_->get_width()),
                         centered_origin(get_size().y, inventory_texture_->get_height()));
    const Rect2 rect = slot_screen_rect(slot, origin.x, origin.y);
    burst_from(pixels, BlockIconArt::icon_rect(rect, scale), scale, inv::kSpend,
               UIShatter::box(rect));
}

// The same for one of the crafting boxes (0..3 inputs, 4 the output preview).
void Inventory::spend_craft_cell(int32_t cell, int32_t block_id) {
    if (inventory_texture_.is_null()) {
        return;
    }
    const Dictionary pixels = BlockIconArt::pixels(block_id);
    const PackedByteArray mask = pixels.get("mask", PackedByteArray());
    if (mask.is_empty()) {
        return;
    }
    const double scale = ui_scale();
    const Vector2 origin(centered_origin(get_size().x, inventory_texture_->get_width()),
                         centered_origin(get_size().y, inventory_texture_->get_height()));
    const Rect2 rect = craft_slot_rect(cell, origin);
    // An input cell's debris lands on the grid it is drawn in; the output preview is outside
    // that grid, so its own cell is its floor.
    const Rect2 landing = cell == inv::kCraftOutput ? rect : craft_grid_bounds(origin);
    burst_from(pixels, BlockIconArt::icon_rect(rect, scale), scale, 1.0,
               UIShatter::box(landing));
}

// The box the 2x2 crafting grid's own debris stays in: the four input cells together.
Rect2 Inventory::craft_grid_bounds(const Vector2& origin) const {
    Rect2 box;
    for (int32_t i = 0; i < inv::kCraftCells; ++i) {
        const Rect2 cell = craft_slot_rect(i, origin);
        box = box.size == Vector2() ? cell : box.merge(cell);
    }
    return box;
}

void Inventory::burst_from(const Dictionary& pixels, const Rect2& icon, double scale,
                          double intensity, const Ref<UIShatterSurface>& surface) {
    if (shards_.is_null()) {
        return;
    }
    shards_->burst(pixels.get("mask", PackedByteArray()), pixels.get("art", Vector2i()),
                   icon.position, scale, Color(1, 1, 1, 1), 0.0,
                   pixels.get("colours", PackedColorArray()), intensity, surface);
}
