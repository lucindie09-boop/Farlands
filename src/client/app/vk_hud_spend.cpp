// The spent-stack shatter: an icon whose stack just emptied comes apart into its own
// texels, from the box it was drawn in. See vk_hud.hpp and vk_icon_art.hpp for the pieces.
//
// The game's rule (`hotbar.cpp::spend_icon`, `inventory_slots.cpp::track_slots`/
// `spend_slot`/`spend_craft_cell`, `crafting_table_menu*.cpp`): a slot whose count falls to
// zero throws the art it was showing -- intensity 1.0 on the hotbar and in the crafting
// grids, the quieter 0.3 inside a pack screen -- and each shard lands on a flat box with
// side walls, the slot's own rect or the craft grid's bounds. A stack that left by being
// THROWN does not shatter: the whole icon is already falling.
//
// V1 keeps one `Burst` for all of it, with the surface carried per shard
// (`shatter_motion.hpp`'s `has_box`), because a burst's own floor fields can only describe
// one rect and debris from two slots can be in the air at once.

#include "src/client/app/vk_hud.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_icon_art.hpp"
#include "ui/block_icon_art.hpp"
#include "ui/crafting_table_layout.hpp"
#include "ui/inventory_layout.hpp"
#include "ui/shatter_motion.hpp"
#include "ui/ui_scale.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// The inventory screen's quiet throw and the table's own: `inv::kSpend` and the table's
// `kSpendIntensity`, both 0.3. The hotbar and the craft cells throw at full strength.
constexpr float kSpendQuiet = 0.3f;
constexpr float kSpendFull = 1.0f;

// The table panel's top-left, the same centred whole-unit origin `draw_table` uses.
void table_panel_origin(VkExtent2D extent, float scale, float& x, float& y) {
    namespace tlayout = farlands::ui::crafting_table_layout;
    x = farlands::ui::ui_scale::centered_origin(static_cast<float>(extent.width),
                                                static_cast<float>(tlayout::kPanelWidth),
                                                scale);
    y = farlands::ui::ui_scale::centered_origin(static_cast<float>(extent.height),
                                                static_cast<float>(tlayout::kPanelHeight),
                                                scale);
}

} // namespace

// One icon's worth of shards: the art's mask and colours from `vk_icon_art`, thrown from
// the icon box with `texel` pixels a texel, every new shard boxed to the landing rect --
// flat floor at its bottom, walls at its sides, `UIShatterSurface::box` exactly.
void HudEffects::spend_icon_burst(int32_t id, float icon_x, float icon_y, float texel,
                           float land_x, float land_y, float land_w, float land_h,
                           float intensity, bool under_overlay) {
    const icon_art::IconArt* art = icon_art::pixels(id);
    if (art == nullptr) {
        return;
    }
    const int32_t was = spend_fx_.shards.count;
    constexpr uint8_t kWhite[4] = {255, 255, 255, 255};
    farlands::ui::shatter::burst_mask(spend_fx_.shards, art->mask, icon_art::IconArt::kSide,
                                      icon_art::IconArt::kSide, icon_x, icon_y, texel,
                                      kWhite, art->colours, 0.0f, intensity);
    for (int32_t i = was; i < spend_fx_.shards.count; ++i) {
        farlands::ui::shatter::Shard& shard = spend_fx_.shards.shards[i];
        shard.has_box = true;
        shard.under_overlay = under_overlay;
        shard.box_floor_y = land_y + land_h;
        shard.box_x0 = land_x;
        shard.box_x1 = land_x + land_w;
    }
    std::printf("[v1] spend: block %d shattered into %d shards\n", id,
                spend_fx_.shards.count - was);
    std::fflush(stdout);
}

// The 36 slots' diff, the game's `track_slots`/`_needs_redraw_body` spend half: a count
// that falls to zero throws the icon the slot was showing. Hotbar slots burst at the bar
// when no screen covers it and at the panel's own cell when one does; pack slots only
// burst while their screen is up, because a closed screen only remembers.
void HudEffects::track_slot_spends(const VoxelEngine::Inventory& inventory) {
    // The shards age on the window's clock, clamped like the hearts' so a stall cannot
    // throw them a second's fall at once.
    const double now = hud_->now_;
    double step = 0.0;
    if (spend_fx_.at >= 0.0 && now > spend_fx_.at) step = now - spend_fx_.at;
    if (step > 0.25) step = 0.25;
    spend_fx_.at = now;
    if (step > 0.0) farlands::ui::shatter::advance(spend_fx_.shards, step);

    constexpr int32_t kSlots =
        VoxelEngine::Inventory::HOTBAR_SIZE + VoxelEngine::Inventory::INVENTORY_SIZE;
    if (!spend_fx_.seen_valid) {
        for (int32_t i = 0; i < kSlots; ++i) {
            spend_fx_.seen_ids[static_cast<size_t>(i)] = hud_detail::inv_slot_id(inventory, i);
            spend_fx_.seen_counts[static_cast<size_t>(i)] =
                hud_detail::inv_slot_count(inventory, i);
        }
        spend_fx_.seen_valid = true;
        return;
    }
    const bool panel = hud_->screens_.inventory_open() || hud_->screens_.table_open();
    for (int32_t i = 0; i < kSlots; ++i) {
        const int32_t id = hud_detail::inv_slot_id(inventory, i);
        const int32_t count = hud_detail::inv_slot_count(inventory, i);
        const int32_t was_id = spend_fx_.seen_ids[static_cast<size_t>(i)];
        const int32_t was_count = spend_fx_.seen_counts[static_cast<size_t>(i)];
        if (was_count > 0 && count == 0 && was_id > 0) {
            if (i < VoxelEngine::Inventory::HOTBAR_SIZE) {
                if (spend_fx_.thrown[static_cast<size_t>(i)]) {
                    // It left by being thrown: the icon is already falling, and a
                    // shatter on top of it would say the drop was destroyed.
                    spend_fx_.thrown[static_cast<size_t>(i)] = false;
                } else {
                    // The bar's own tracker fires whatever is open; a panel that also
                    // draws the slot throws its own, quieter burst on top of it.
                    if (panel) {
                        spend_hotbar_strip(i, was_id);
                    }
                    spend_slot_icon(i, was_id);
                }
            } else if (panel) {
                spend_slot_icon(i, was_id);
            }
        }
        spend_fx_.seen_ids[static_cast<size_t>(i)] = id;
        spend_fx_.seen_counts[static_cast<size_t>(i)] = count;
    }
}

// Where slot `slot`'s icon sits and what its debris lands on, resolved against the screen
// that is actually drawing it: the table's panel, the pack's, or the bare bar. The pack
// screens throw at the quiet 0.3 (`inv::kSpend`/`kSpendIntensity`); the bar at full strength.
void HudEffects::spend_slot_icon(int32_t slot, int32_t id) {
    float cell_x = 0.0f;
    float cell_y = 0.0f;
    float cell_side = 0.0f;
    float ui_scale = hud_->scale_;
    bool panel = true;
    if (hud_->screens_.table_open()) {
        namespace tlayout = farlands::ui::crafting_table_layout;
        float px = 0.0f;
        float py = 0.0f;
        table_panel_origin(hud_->extent_, hud_->scale_, px, py);
        cell_x = px + static_cast<float>(tlayout::slot_x(slot)) * hud_->scale_;
        cell_y = py + static_cast<float>(tlayout::slot_y(slot)) * hud_->scale_;
        cell_side = static_cast<float>(tlayout::kSlotSizePx) * hud_->scale_;
    } else if (hud_->screens_.inventory_open()) {
        namespace layout = farlands::ui::inventory_layout;
        float px = 0.0f;
        float py = 0.0f;
        hud_detail::inventory_panel_geometry(hud_->extent_, hud_->scale_, px, py, ui_scale);
        const layout::Rect rect = layout::slot_rect(slot, px, py, ui_scale);
        cell_x = static_cast<float>(rect.x);
        cell_y = static_cast<float>(rect.y);
        cell_side = static_cast<float>(rect.w);
    } else {
        panel = false;
        float strip_x = 0.0f;
        float strip_y = 0.0f;
        hud_->hotbar_origin(strip_x, strip_y);
        cell_x = strip_x + (1.0f + 20.0f * static_cast<float>(slot)) * hud_->scale_;
        cell_y = strip_y + 1.0f * hud_->scale_;
        cell_side = 20.0f * hud_->scale_;
    }
    const VoxelEngine::IconBox icon =
        VoxelEngine::icon_box(cell_x, cell_y, cell_side, cell_side, ui_scale);
    const float ix = static_cast<float>(icon.x);
    const float iy = static_cast<float>(icon.y);
    const float is = static_cast<float>(icon.size);
    if (panel) {
        // A panel slot's debris lands on the whole cell, a little wider than the icon, and
        // draws over the screen that holds it.
        spend_icon_burst(id, ix, iy, ui_scale, cell_x, cell_y, cell_side, cell_side,
                         kSpendQuiet, false);
    } else {
        // The bar's slot_rect IS the 16-unit fill the icon fills, so the icon's own box is
        // the landing box too (`Hotbar::slot_rect`/`slot_icon_rect`). Its debris belongs to
        // the HUD node, so it draws under whatever screen's scrim covers the bar.
        spend_icon_burst(id, ix, iy, ui_scale, ix, iy, is, is, kSpendFull, true);
    }
}

// The strip's own burst, the `else` half of `spend_slot_icon` pulled out so a panel's
// tracker and the bar's can both fire for the one slot that emptied.
void HudEffects::spend_hotbar_strip(int32_t slot, int32_t id) {
    float strip_x = 0.0f;
    float strip_y = 0.0f;
    hud_->hotbar_origin(strip_x, strip_y);
    const float cell_x = strip_x + (1.0f + 20.0f * static_cast<float>(slot)) * hud_->scale_;
    const float cell_y = strip_y + 1.0f * hud_->scale_;
    const float cell_side = 20.0f * hud_->scale_;
    const VoxelEngine::IconBox icon =
        VoxelEngine::icon_box(cell_x, cell_y, cell_side, cell_side, hud_->scale_);
    const float ix = static_cast<float>(icon.x);
    const float iy = static_cast<float>(icon.y);
    const float is = static_cast<float>(icon.size);
    spend_icon_burst(id, ix, iy, hud_->scale_, ix, iy, is, is, kSpendFull, true);
}

// A 2x2 craft cell (`cell` 0..3) or the output preview (4) emptied by a craft: the game's
// `spend_craft_cell`. Inputs' debris stays inside the grid's bounds; the output's lands on
// its own cell.
void HudEffects::spend_craft_icon(int32_t cell, int32_t id) {
    namespace layout = farlands::ui::inventory_layout;
    float px = 0.0f;
    float py = 0.0f;
    float ui_scale = 1.0f;
    hud_detail::inventory_panel_geometry(hud_->extent_, hud_->scale_, px, py, ui_scale);
    const layout::Rect rect = layout::craft_rect(cell, px, py, ui_scale);
    const layout::Rect landing =
        cell == layout::kCraftOutput ? rect : layout::craft_grid_bounds(px, py, ui_scale);
    const VoxelEngine::IconBox icon =
        VoxelEngine::icon_box(rect.x, rect.y, rect.w, rect.h, ui_scale);
    spend_icon_burst(id, static_cast<float>(icon.x), static_cast<float>(icon.y), ui_scale,
                     static_cast<float>(landing.x), static_cast<float>(landing.y),
                     static_cast<float>(landing.w), static_cast<float>(landing.h), kSpendFull,
                     false);
}

// The same for the table's grid: cells 0..8 are the inputs (debris lands on the grid's
// bounds), `kCellCount` is the output preview on its own cell.
void HudEffects::spend_table_icon(int32_t cell, int32_t id) {
    namespace tlayout = farlands::ui::crafting_table_layout;
    float px = 0.0f;
    float py = 0.0f;
    table_panel_origin(hud_->extent_, hud_->scale_, px, py);
    float cell_x = 0.0f;
    float cell_y = 0.0f;
    float cell_side = 0.0f;
    if (cell == tlayout::kCellCount) {
        cell_x = px + static_cast<float>(tlayout::kOutX) * hud_->scale_;
        cell_y = py + static_cast<float>(tlayout::kOutY) * hud_->scale_;
        cell_side = static_cast<float>(tlayout::kOutSize) * hud_->scale_;
    } else {
        cell_x = px + static_cast<float>(tlayout::cell_x(cell)) * hud_->scale_;
        cell_y = py + static_cast<float>(tlayout::cell_y(cell)) * hud_->scale_;
        cell_side = static_cast<float>(tlayout::kCellSize) * hud_->scale_;
    }
    // The inputs' debris stays inside the 3x3's bounds; the output's lands on its own cell.
    float land_x = cell_x;
    float land_y = cell_y;
    float land_w = cell_side;
    float land_h = cell_side;
    if (cell != tlayout::kCellCount) {
        float right = cell_x + cell_side;
        float bottom = cell_y + cell_side;
        land_x = cell_x;
        land_y = cell_y;
        for (int32_t i = 0; i < tlayout::kCellCount; ++i) {
            const float x = px + static_cast<float>(tlayout::cell_x(i)) * hud_->scale_;
            const float y = py + static_cast<float>(tlayout::cell_y(i)) * hud_->scale_;
            const float side = static_cast<float>(tlayout::kCellSize) * hud_->scale_;
            land_x = std::min(land_x, x);
            land_y = std::min(land_y, y);
            right = std::max(right, x + side);
            bottom = std::max(bottom, y + side);
        }
        land_w = right - land_x;
        land_h = bottom - land_y;
    }
    const VoxelEngine::IconBox icon = VoxelEngine::icon_box(
        cell_x, cell_y, cell_side, cell_side, hud_->scale_);
    spend_icon_burst(id, static_cast<float>(icon.x), static_cast<float>(icon.y), hud_->scale_,
                     land_x, land_y, land_w, land_h, kSpendFull, false);
}

// One half of the batch per call: `under` takes the shards a screen's scrim must cover (the
// hotbar's own debris), the other half the ones a panel draws on top of it. The game's split
// is node order -- the Hotbar's `draw_shards` runs inside the HUD, every screen's scrim in a
// CanvasLayer above it.
void HudEffects::draw_spend_shards(bool under) {
    for (int32_t i = 0; i < spend_fx_.shards.count; ++i) {
        const farlands::ui::shatter::Shard& shard = spend_fx_.shards.shards[i];
        if (shard.under_overlay != under) continue;
        const auto alpha = static_cast<uint8_t>(
            static_cast<float>(shard.a) * farlands::ui::shatter::fade_of(shard));
        if (alpha == 0) continue;
        hud_->ui_.add_rect(std::floor(shard.x), std::floor(shard.y), shard.size, shard.size,
                     UiColour{shard.r, shard.g, shard.b, alpha});
    }
}

} // namespace detail
} // namespace vk1
