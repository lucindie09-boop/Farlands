// The campfire screen: opening it, ticking every fire and drawing the menu.
//
// The fire's contents are NOT the screen's -- they live in `campfires_`, the
// store `core/campfire.hpp` defines, keyed by the block's world position, so a
// fire keeps its fuel, its progress and its result with the menu closed. What
// this file owns is the menu's own picture: the panel art, the flame overlay
// filled bottom-up from burn_left / burn_total, the arrow filled left-right
// from cook_left / cook_total, the three stations and the pack's 36 slots the
// panel carries (`ui/campfire_layout.hpp` has the numbers).
//
// `tick_campfires` is the world's half: it runs the book's rules for every
// fire once a frame -- lit or not, menu up or not -- then writes each fire's
// lit flag back to its block, because the lit state IS a different block id
// (`campfire_lit`), the same swap the old right-click toggle used to make by
// hand. A fire whose block cannot be read -- its chunk unloaded, which reads
// as air -- is WIPED, not dropped: walking away loses the contents, and the
// kept entry is what lets a `campfire_lit` block downgrade when its chunk
// reloads.

#include "src/client/app/vk_hud.hpp"

#include "core/block_types.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_hud_inventory_effects.hpp"

#include "ui/campfire_layout.hpp"
#include "ui/ui_scale.hpp"
#include "world/block_editor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {

using namespace hud_detail;
namespace clayout = farlands::ui::campfire_layout;

void HudScreens::open_campfire(int32_t x, int32_t y, int32_t z) {
    // The state exists before the screen does: a fire placed and never opened
    // still burns once it has fuel, and opening is what puts items in it.
    campfires_.at(x, y, z);
    campfire_x_ = x;
    campfire_y_ = y;
    campfire_z_ = z;
    campfire_open_ = true;
    campfire_hover_station_ = -1;
    campfire_hover_slot_ = -1;
    // One screen at a time, the table's own rule: the pack it may have been
    // opened from goes.
    set_inventory_open(false);
    set_table_open(false);
}

VoxelEngine::CampfireState* HudScreens::open_fire() {
    return campfires_.find(campfire_x_, campfire_y_, campfire_z_);
}

void HudScreens::tick_campfires(float dt, VoxelEngine::BlockEditor& editor) {
    // A hitch must not burn a minute of fuel in one frame.
    campfires_.tick_all(std::min(dt, 0.5f), campfire_book_);
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    const int32_t unlit = static_cast<int32_t>(
        registry.get_block_id_by_name("campfire"));
    const int32_t lit = static_cast<int32_t>(
        registry.get_block_id_by_name("campfire_lit"));
    if (unlit == static_cast<int32_t>(VoxelEngine::BlockIDs::AIR) ||
        lit == static_cast<int32_t>(VoxelEngine::BlockIDs::AIR)) {
        return;
    }
    for (auto& [key, fire] : campfires_.fires()) {
        (void)key;
        const int block = editor.query_block(fire.x, fire.y, fire.z);
        if (block == unlit && fire.lit()) {
            editor.place_block(fire.x, fire.y, fire.z,
                               static_cast<VoxelEngine::BlockID>(lit), true);
        } else if (block == lit && !fire.lit()) {
            editor.place_block(fire.x, fire.y, fire.z,
                               static_cast<VoxelEngine::BlockID>(unlit), true);
        } else if (block != unlit && block != lit) {
            // Neither campfire id: the chunk is unloaded (it reads as air) or
            // the block is gone. The contents are wiped -- walking away loses
            // the fire -- but the entry stays so that a `campfire_lit` block
            // which reloads is still downgraded by the branch above.
            fire.wipe();
        }
    }
}

namespace {
bool g_missing_art_reported = false;
} // namespace

void HudScreens::draw_campfire(VkExtent2D extent, const VoxelEngine::Inventory& inventory) {
    const float scale = hud_->scale_;
    const float width = static_cast<float>(clayout::kPanelWidth) * scale;
    const float height = static_cast<float>(clayout::kPanelHeight) * scale;
    const float panel_x = farlands::ui::ui_scale::centered_origin(
        static_cast<float>(extent.width), static_cast<float>(clayout::kPanelWidth), scale);
    const float panel_y = farlands::ui::ui_scale::centered_origin(
        static_cast<float>(extent.height), static_cast<float>(clayout::kPanelHeight), scale);

    hud_->ui_.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                       static_cast<float>(extent.height), kDimColour);
    add_screen_vignette(hud_->ui_, extent);
    add_inventory_shadow(hud_->ui_, panel_x, panel_y, width, height, scale);

    const GuiSprite& panel_art = hud_->ui_.art_campfire_menu();
    const bool art = sprite_has_area(panel_art);
    if (art) {
        hud_->ui_.add_gui(panel_x, panel_y, width, height, panel_art.u0, panel_art.v0,
                          panel_art.u1, panel_art.v1, UiColour{});
    } else {
        if (!g_missing_art_reported) {
            g_missing_art_reported = true;
            std::printf("[v1] campfire: campfire_menu.png is not in the UI atlas, "
                        "the panel is drawn flat\n");
            std::fflush(stdout);
        }
        hud_->ui_.add_rect(panel_x, panel_y, width, height, UiColour{125, 124, 124, 255});
    }

    const VoxelEngine::CampfireState* fire =
        campfires_.find(campfire_x_, campfire_y_, campfire_z_);

    // The flame: the overlay's bottom h texels, where h is the fuel left as a
    // fraction of the piece's own burn time. The art shows the empty flame, so
    // only the filled part is drawn, bottom-up.
    if (fire != nullptr && fire->burn_total > 0.0f) {
        const int32_t h = std::clamp(
            static_cast<int32_t>(std::ceil(
                static_cast<double>(clayout::kFlameH) * fire->burn_left / fire->burn_total)),
            0, clayout::kFlameH);
        if (h > 0) {
            const GuiSprite& flame = hud_->ui_.art_campfire_flame();
            const float v_span = flame.v1 - flame.v0;
            const float v0 = flame.v0 + v_span * static_cast<float>(clayout::kFlameH - h) /
                                          static_cast<float>(clayout::kFlameH);
            hud_->ui_.add_gui(panel_x + static_cast<float>(clayout::kFlameX) * scale,
                              panel_y + static_cast<float>(clayout::kFlameTop +
                                                           clayout::kFlameH - h) *
                                              scale,
                              static_cast<float>(clayout::kFlameW) * scale,
                              static_cast<float>(h) * scale, flame.u0, v0, flame.u1,
                              flame.v1, UiColour{});
        }
    }

    // The arrow: the overlay's left w texels, w the cook progress as a fraction
    // of one item's time.
    if (fire != nullptr && fire->cook_total > 0.0f) {
        const int32_t w = std::clamp(
            static_cast<int32_t>(std::floor(
                static_cast<double>(clayout::kArrowW) *
                std::min(static_cast<double>(fire->cook_left) / fire->cook_total, 1.0))),
            0, clayout::kArrowW);
        if (w > 0) {
            const GuiSprite& arrow = hud_->ui_.art_campfire_arrow();
            const float u_span = arrow.u1 - arrow.u0;
            const float u1 = arrow.u0 + u_span * static_cast<float>(w) /
                                          static_cast<float>(clayout::kArrowW);
            hud_->ui_.add_gui(panel_x + static_cast<float>(clayout::kArrowX) * scale,
                              panel_y + static_cast<float>(clayout::kArrowY) * scale,
                              static_cast<float>(w) * scale,
                              static_cast<float>(clayout::kArrowH) * scale, arrow.u0,
                              arrow.v0, u1, arrow.v1, UiColour{});
        }
    }

    // The three stations. The output takes results only; the pointer file owns
    // that rule. A station with no fire behind it draws empty.
    for (int32_t station = 0; station < 3; ++station) {
        const float sx = panel_x + static_cast<float>(clayout::icon_x(station)) * scale;
        const float sy = panel_y + static_cast<float>(clayout::icon_y(station)) * scale;
        const float side = static_cast<float>(clayout::kIconSize) * scale;
        if (campfire_hover_station_ == station) {
            // The station's own hover crop, over its whole inner box -- the
            // fill and the shadow bevel the art gives it -- under the icon,
            // the same order the pack's slots keep.
            const GuiSprite& lit = hud_->ui_.art_campfire_station_hover();
            const float box_x =
                panel_x + static_cast<float>(clayout::station_slot_x(station)) * scale;
            const float box_y =
                panel_y + static_cast<float>(clayout::station_slot_y(station)) * scale;
            const float box_w =
                static_cast<float>(clayout::station_slot_w(station)) * scale;
            const float box_h =
                static_cast<float>(clayout::station_slot_h(station)) * scale;
            if (sprite_has_area(lit)) {
                hud_->ui_.add_gui(box_x, box_y, box_w, box_h, lit.u0, lit.v0, lit.u1, lit.v1,
                                  UiColour{});
            }
        }
        farlands::ui::craft_cells::Stack contents{};
        if (fire != nullptr) {
            const VoxelEngine::CampfireSlot& slot =
                station == 0 ? fire->input : station == 1 ? fire->fuel : fire->output;
            contents.id = slot.id;
            contents.count = slot.count;
        }
        hud_->draw_stack(contents, sx, sy, side, scale);
    }

    // The 36 inventory slots, on the same terms as the table's: the panel's own
    // art carries them and the hover is the pack's crop.
    for (int32_t slot = 0; slot < clayout::kTotalSlots; ++slot) {
        const float sx = panel_x + static_cast<float>(clayout::slot_x(slot)) * scale;
        const float sy = panel_y + static_cast<float>(clayout::slot_y(slot)) * scale;
        const float slot_side = static_cast<float>(clayout::kSlotSizePx) * scale;
        if (campfire_hover_slot_ == slot) {
            const GuiSprite& lit = hud_->ui_.art_slot_hover();
            if (sprite_has_area(lit)) {
                hud_->ui_.add_gui(sx, sy, slot_side, slot_side, lit.u0, lit.v0, lit.u1,
                                  lit.v1, UiColour{});
            }
        }
        farlands::ui::craft_cells::Stack contents{};
        contents.id = hud_detail::inv_slot_id(inventory, slot);
        contents.count = hud_detail::inv_slot_count(inventory, slot);
        hud_->draw_stack(contents, sx, sy, slot_side, scale);
    }

    // The stack the cursor carries, over everything -- the same last draw every
    // item screen ends on.
    if (farlands::ui::craft_cells::holding(hand_)) {
        const float hand_side = 16.0f * scale;
        hud_->draw_stack(hand_, cursor_x_ - hand_side * 0.5f, cursor_y_ - hand_side * 0.5f,
                         hand_side, scale);
    }
}

} // namespace detail
} // namespace vk1
