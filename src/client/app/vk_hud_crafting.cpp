// The crafting table's 3x3 screen: the game's own grid geometry (ui/crafting_table_layout.hpp),
// the game's own click and recipe rules (ui/craft_cells.hpp, core/crafting.hpp), the game's own
// panel art, and the cursor that says which cell the pointer is over.
//
// The art is `assets/textures/gui/crafting_table.png` -- 218 x 205 texels, the exact size the
// layout header names, because that header was written from the game's own screen. The UI atlas
// already carries it (`GuiRenderer::art_table`), so the panel is one quad and needs no second
// texture in the pass; the cells, their frames and the arrow are all in the picture.
//
// With the art up, the synthetic grey cell boxes the screen drew first are GONE: they were the
// stand-in for this file, and drawing them over the art would hide the cells the art already
// shows. Only the fallback (an atlas without the file) still draws them, so a run without the
// picture is a plain but readable grid.
//
// The cursor is the game's own hover: a pixel-copy of the cell's art with only its #7e7d7d fill
// lightened (`vk_ui_atlas.cpp`, the same crops the inventory's 2x2 grid uses). An input cell is
// 18 units and that crop is an 18-unit cell, so it is drawn 1:1. The table's output cell is 26
// units while the crop is the inventory's 17-unit one, so the output's hover is CENTRED at its
// own 17 units rather than stretched to 26: a stretched 17-texel crop of a 1-pixel frame reads
// as a fat border, and the game never asks a crop to scale.

#include "src/client/app/vk_hud.hpp"

#include "core/block_table.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_hud_inventory_effects.hpp"

#include "core/block_types.hpp"
#include "ui/crafting_table_layout.hpp"
#include "ui/inventory_layout.hpp"
#include "ui/ui_scale.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace vk1 {
namespace detail {

using namespace hud_detail;

namespace {

// The panel's own picture: the file the game's screen draws and the layout header measures.
constexpr const char* kTableArtFile = "crafting_table.png";

// One line a run. The pointer is what the line is about, so it is said by the first DRAW (the
// open happens before a frame exists and before the pointer has a position). A table that is
// opened twice says it again, which is why `open_table` clears it.
bool g_reported = false;
// The art's own lesson, also one line: an atlas without the file is a different picture, and a
// silent one would look like a layout bug.
bool g_missing_art_reported = false;

// The output hover crop is the inventory's, not the table's (see the file's header): the atlas
// builds its four recoloured crops from `inventory.png`, and the output's is that screen's
// 17-unit box. Drawn at its own size, so its 1-pixel frame stays 1 pixel.
constexpr float kOutHoverArtUnits =
    static_cast<float>(farlands::ui::inventory_layout::kCraftOutSize);

} // namespace

bool HudScreens::load() {
    // The recipes are the game's: the same document, parsed by the same code, so a
    // recipe added for the game shows up here with no second list to keep in step.
    // The recipes name the game's blocks, so the block table has to be the game's
    // too before the book is read: against the built-in subset every recipe would be
    // skipped as naming an unknown block.
    VoxelEngine::load_block_table();
    // The grid starts with four planks, which the game's own recipes turn into a
    // crafting table: V1 cannot mine yet, so without this the grid would always be
    // empty and the recipe preview would have nothing to show.
    const VoxelEngine::BlockID planks =
        VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name("oak_planks");
    for (auto& cell : craft_) {
        cell.id = static_cast<int32_t>(planks);
        cell.count = planks != VoxelEngine::BlockIDs::AIR ? 1 : 0;
    }
    std::ifstream file("data/recipes.json", std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    std::string error;
    if (!file || !recipes_.load_from_json(text.str(), &error)) {
        std::fprintf(stderr, "[v1] recipes: none (%s)\n", error.c_str());
    } else {
        std::printf("[v1] recipes: %zu loaded, %d-wide grid\n", recipes_.recipes().size(),
                    recipes_.grid_size);
    }
    // The campfire's own book: fuels and cook recipes from data/campfire.json,
    // the same read-the-file pattern the recipes above use.
    std::ifstream campfire_file("data/campfire.json", std::ios::binary);
    std::ostringstream campfire_text;
    campfire_text << campfire_file.rdbuf();
    std::string campfire_error;
    if (!campfire_file ||
        !campfire_book_.load_from_json(campfire_text.str(), &campfire_error)) {
        std::fprintf(stderr, "[v1] campfire: no book (%s)\n", campfire_error.c_str());
    } else {
        std::printf("[v1] campfire: %zu fuels, %zu recipes\n", campfire_book_.fuel_count(),
                    campfire_book_.recipe_count());
    }
    return true;
}

bool HudScreens::open_table() {
    // The first recipe the table's grid can make: a shaped pattern wider than the inventory's own
    // 2x2, which is the reason the table exists. The cells are filled from its pattern, so the
    // screen shows a grid that really matches.
    g_reported = false;
    const VoxelEngine::CraftingRecipe* seeded = nullptr;
    for (const VoxelEngine::CraftingRecipe& recipe : recipes_.recipes()) {
        if (recipe.type != VoxelEngine::CraftingRecipe::Type::Shaped) continue;
        if (recipe.shape_width <= recipes_.grid_size) continue;
        seeded = &recipe;
        break;
    }
    table_cells_ = {};
    seeded_shape_width_ = 0;
    if (seeded == nullptr) {
        std::printf("[v1] table: no recipe needs a %dx%d grid\n",
                    farlands::ui::crafting_table_layout::kCells,
                    farlands::ui::crafting_table_layout::kCells);
        return false;
    }
    for (int32_t row = 0; row < seeded->shape_height; ++row) {        for (int32_t column = 0; column < seeded->shape_width; ++column) {
            const VoxelEngine::BlockID id =
                seeded->shaped_cells[static_cast<size_t>(row) *
                                         static_cast<size_t>(seeded->shape_width) +
                                     static_cast<size_t>(column)];
            if (id == VoxelEngine::BlockIDs::AIR) continue;
            const int32_t index = row * farlands::ui::crafting_table_layout::kCells + column;
            table_cells_[static_cast<size_t>(index)].id = static_cast<int32_t>(id);
            table_cells_[static_cast<size_t>(index)].count = 1;
        }
    }
    seeded_shape_width_ = seeded->shape_width;
    table_open_ = true;
    table_hover_slot_ = -1;
    // The table's screen and the pack's are exclusive: a right press on a table uses it, and the
    // pack it was opened from goes, because a button belongs to one screen at a time.
    set_inventory_open(false);
    set_campfire_open(false);

    // The proof: the same grid read back through the game's matcher.
    return refresh_table_result();
}

bool HudScreens::refresh_table_result() {
    using namespace farlands::ui::crafting_table_layout;
    VoxelEngine::CraftCellState grid[kCellCount] = {};
    for (int32_t i = 0; i < kCellCount; ++i) {
        grid[i].id = static_cast<VoxelEngine::BlockID>(table_cells_[static_cast<size_t>(i)].id);
        grid[i].count = table_cells_[static_cast<size_t>(i)].count;
    }
    const VoxelEngine::CraftingRecipe* made = VoxelEngine::match_grid(recipes_, grid, kCells);
    if (made == nullptr) {
        table_recipe_ = nullptr;
        table_result_ = {};
        std::printf("[v1] table: a %dx%d grid of %d blocks matches no recipe\n", kCells, kCells,
                    seeded_shape_width_);
        return false;
    }
    table_recipe_ = made;
    table_result_.id = made->result.block_id;
    table_result_.count = made->result.count;
    std::printf("[v1] table: the %dx%d pattern makes %d x %d in the %dx%d grid\n",
                made->shape_width, made->shape_height, made->result.count, made->result.block_id,
                kCells, kCells);
    return true;
}

void HudScreens::draw_table(VkExtent2D extent, const VoxelEngine::Inventory& inventory) {
    using namespace farlands::ui::crafting_table_layout;
    const float scale = hud_->scale_;
    const float width = static_cast<float>(kPanelWidth) * scale;
    const float height = static_cast<float>(kPanelHeight) * scale;
    // Centred on the game's whole-unit grid, not on a half pixel: an odd viewport would leave the
    // panel's art resampled (`UIScale::centered_origin`).
    const float panel_x = farlands::ui::ui_scale::centered_origin(
        static_cast<float>(extent.width), static_cast<float>(kPanelWidth), scale);
    const float panel_y = farlands::ui::ui_scale::centered_origin(
        static_cast<float>(extent.height), static_cast<float>(kPanelHeight), scale);

    // What the pack does behind its panel, for the same reason: a table over an undimmed world
    // reads as a picture of a table rather than as a screen.
    hud_->ui_.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                       static_cast<float>(extent.height), kDimColour);
    add_screen_vignette(hud_->ui_, extent);
    add_inventory_shadow(hud_->ui_, panel_x, panel_y, width, height, scale);

    // The panel: the game's own picture, one quad. Without it the screen keeps the flat fill and
    // the grey cell boxes it drew before the art was wired, which is still a readable grid.
    const GuiSprite& panel_art = hud_->ui_.art_table();
    const bool art = sprite_has_area(panel_art);
    if (art) {
        hud_->ui_.add_gui(panel_x, panel_y, width, height, panel_art.u0, panel_art.v0,
                          panel_art.u1, panel_art.v1, UiColour{});
    } else {
        if (!g_missing_art_reported) {
            g_missing_art_reported = true;
            std::printf("[v1] crafting: %s is not in the UI atlas, the panel is drawn flat\n",
                        kTableArtFile);
            std::fflush(stdout);
        }
        hud_->ui_.add_rect(panel_x, panel_y, width, height, UiColour{198, 168, 118, 255});
        hud_->ui_.add_rect(panel_x, panel_y, width, 2.0f * scale,
                           UiColour{60, 44, 24, 255});
    }

    // The cursor: the cell the pointer is over, in the panel's own units. The pointer is in
    // framebuffer pixels, so the panel's origin and the screen's scale are what turn one into the
    // other -- the same conversion `crafting_table_layout::cell_at` documents.
    int32_t hover_cell = -1;
    bool hover_output = false;
    if (hud_->pointer_.known) {
        const float local_x = (cursor_x_ - panel_x) / scale;
        const float local_y = (cursor_y_ - panel_y) / scale;
        hover_cell = cell_at(static_cast<double>(local_x), static_cast<double>(local_y));
        // The output is its own box, outside the 3x3 the grid's own rule covers: the same
        // rectangle the icons are drawn in below.
        hover_output = !(local_x < static_cast<float>(kOutX) ||
                         local_y < static_cast<float>(kOutY) ||
                         local_x >= static_cast<float>(kOutX + kOutSize) ||
                         local_y >= static_cast<float>(kOutY + kOutSize));
        if (hover_output) hover_cell = -1;
    }

    if (!g_reported) {
        g_reported = true;
        // The output is cell `kCellCount` (9) in the game's own numbering -- the nine inputs are
        // 0..8 and the preview is the tenth box -- so one number names either box unambiguously.
        std::printf("[v1] crafting: panel %s at %dx%d, cursor on cell %d\n", kTableArtFile,
                    kPanelWidth, kPanelHeight, hover_output ? kCellCount : hover_cell);
        std::fflush(stdout);
    }

    const float side = static_cast<float>(kCellSize) * scale;
    for (int32_t cell = 0; cell < kCellCount; ++cell) {
        const float x = panel_x + static_cast<float>(cell_x(cell)) * scale;
        const float y = panel_y + static_cast<float>(cell_y(cell)) * scale;
        if (art) {
            // The hover replaces the cell's own fill only, under the icon, which is the game's
            // order (`draw_craft_cell` draws the hover, then the stack).
            if (hover_cell == cell) {
                const GuiSprite& lit = hud_->ui_.art_craft_hover();
                if (sprite_has_area(lit)) {
                    hud_->ui_.add_gui(x, y, side, side, lit.u0, lit.v0, lit.u1, lit.v1,
                                      UiColour{});
                }
            }
        } else {
            hud_->ui_.add_rect(x, y, side, side, UiColour{139, 139, 139, 255});
            hud_->ui_.add_rect(x + scale, y + scale, side - 2.0f * scale, side - 2.0f * scale,
                               UiColour{78, 78, 78, 255});
        }
        hud_->draw_stack(table_cells_[static_cast<size_t>(cell)], x, y, side, scale);
    }

    const float out_x = panel_x + static_cast<float>(kOutX) * scale;
    const float out_y = panel_y + static_cast<float>(kOutY) * scale;
    const float out_side = static_cast<float>(kOutSize) * scale;
    if (art) {
        if (hover_output) {
            // Centred at the crop's own 17 units, not stretched to the cell's 26: see the file's
            // header for why a stretched frame reads as a fat one.
            const GuiSprite& lit = hud_->ui_.art_out_hover();
            const float lit_side = static_cast<float>(kOutHoverArtUnits) * scale;
            const float inset = (out_side - lit_side) * 0.5f;
            if (sprite_has_area(lit)) {
                hud_->ui_.add_gui(out_x + inset, out_y + inset, lit_side, lit_side, lit.u0,
                                  lit.v0, lit.u1, lit.v1, UiColour{});
            }
        }
    } else {
        hud_->ui_.add_rect(out_x, out_y, out_side, out_side, UiColour{139, 139, 139, 255});
        hud_->ui_.add_rect(out_x + scale, out_y + scale, out_side - 2.0f * scale,
                           out_side - 2.0f * scale, UiColour{78, 78, 78, 255});
    }
    hud_->draw_stack(table_result_, out_x, out_y, out_side, scale);

    // The 36 inventory slots the panel's own art carries: the pack's three rows and the
    // hotbar's, numbered the way the inventory screen numbers them. `slot_x`/`slot_y` is the
    // game's `slot_screen_rect` arithmetic. The hover recolour is the inventory's own crop --
    // the game builds a table-specific one off its panel, which V1's atlas does not carry.
    for (int32_t slot = 0; slot < farlands::ui::crafting_table_layout::kTotalSlots; ++slot) {
        const float sx = panel_x +
                         static_cast<float>(farlands::ui::crafting_table_layout::slot_x(slot)) *
                             scale;
        const float sy = panel_y +
                         static_cast<float>(farlands::ui::crafting_table_layout::slot_y(slot)) *
                             scale;
        const float slot_side = static_cast<float>(
                                    farlands::ui::crafting_table_layout::kSlotSizePx) *
                                scale;
        if (table_hover_slot_ == slot) {
            const GuiSprite& lit = hud_->ui_.art_slot_hover();
            if (sprite_has_area(lit)) {
                hud_->ui_.add_gui(sx, sy, slot_side, slot_side, lit.u0, lit.v0, lit.u1, lit.v1,
                                  UiColour{});
            }
        }
        farlands::ui::craft_cells::Stack contents{};
        contents.id = hud_detail::inv_slot_id(inventory, slot);
        contents.count = hud_detail::inv_slot_count(inventory, slot);
        hud_->draw_stack(contents, sx, sy, slot_side, scale);
    }

    // The stack the cursor carries, over everything the screen drew -- the game's `_draw`
    // ends on it for the same reason: it is the thing being dragged.
    if (farlands::ui::craft_cells::holding(hand_)) {
        const float hand_side = 16.0f * scale;
        hud_->draw_stack(hand_, cursor_x_ - hand_side * 0.5f, cursor_y_ - hand_side * 0.5f,
                         hand_side, scale);
    }
}

} // namespace detail
} // namespace vk1
