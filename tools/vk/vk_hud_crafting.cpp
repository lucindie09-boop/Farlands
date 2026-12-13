// The crafting table's 3x3 screen: the game's own grid geometry (ui/crafting_table_layout.hpp),
// the game's own click and recipe rules (ui/craft_cells.hpp, core/crafting.hpp), and the panel
// drawn as frames around the cells.
//
// What it does not have yet: the table's own panel art (the UI pass samples one gui texture, and
// that texture is the inventory's) and a cursor of its own, so the cells are drawn and matched but
// not clicked.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_hud_internal.hpp"

#include "core/block_types.hpp"
#include "ui/crafting_table_layout.hpp"
#include "ui/ui_scale.hpp"

#include <cstdio>
#include <cstdint>

namespace vk1 {
namespace detail {

using namespace hud_detail;

bool Hud::open_table() {
    // The first recipe the table's grid can make: a shaped pattern wider than the inventory's own
    // 2x2, which is the reason the table exists. The cells are filled from its pattern, so the
    // screen shows a grid that really matches.
    const VoxelEngine::CraftingRecipe* seeded = nullptr;
    for (const VoxelEngine::CraftingRecipe& recipe : recipes_.recipes()) {
        if (recipe.type != VoxelEngine::CraftingRecipe::Type::Shaped) continue;
        if (recipe.shape_width <= recipes_.grid_size) continue;
        seeded = &recipe;
        break;
    }
    table_cells_ = {};
    if (seeded == nullptr) {
        std::printf("[v1] table: no recipe needs a %dx%d grid\n",
                    farlands::ui::crafting_table_layout::kCells,
                    farlands::ui::crafting_table_layout::kCells);
        return false;
    }
    for (int32_t row = 0; row < seeded->shape_height; ++row) {
        for (int32_t column = 0; column < seeded->shape_width; ++column) {
            const VoxelEngine::BlockID id =
                seeded->shaped_cells[static_cast<size_t>(row * seeded->shape_width + column)];
            if (id == VoxelEngine::BlockIDs::AIR) continue;
            const int32_t index = row * farlands::ui::crafting_table_layout::kCells + column;
            table_cells_[static_cast<size_t>(index)].id = static_cast<int32_t>(id);
            table_cells_[static_cast<size_t>(index)].count = 1;
        }
    }
    table_open_ = true;

    // The proof: the same grid read back through the game's matcher.
    VoxelEngine::CraftCellState grid[farlands::ui::crafting_table_layout::kCellCount] = {};
    for (int32_t i = 0; i < farlands::ui::crafting_table_layout::kCellCount; ++i) {
        grid[i].id = static_cast<VoxelEngine::BlockID>(table_cells_[static_cast<size_t>(i)].id);
        grid[i].count = table_cells_[static_cast<size_t>(i)].count;
    }
    const VoxelEngine::CraftingRecipe* made = VoxelEngine::match_grid(
        recipes_, grid, farlands::ui::crafting_table_layout::kCells);
    if (made == nullptr) {
        std::printf("[v1] table: a %dx%d grid of %d blocks matches no recipe\n",
                    farlands::ui::crafting_table_layout::kCells,
                    farlands::ui::crafting_table_layout::kCells, seeded->shape_width);
        return true;
    }
    table_result_.id = made->result.block_id;
    table_result_.count = made->result.count;
    std::printf("[v1] table: the %dx%d pattern makes %d x %d in the %dx%d grid\n",
                made->shape_width, made->shape_height, made->result.count, made->result.block_id,
                farlands::ui::crafting_table_layout::kCells,
                farlands::ui::crafting_table_layout::kCells);
    return true;
}

void Hud::draw_table(VkExtent2D extent) {
    using namespace farlands::ui::crafting_table_layout;
    const float scale = scale_;
    const float width = static_cast<float>(kPanelWidth) * scale;
    const float height = static_cast<float>(kPanelHeight) * scale;
    // Centred on the game's whole-unit grid, not on a half pixel: an odd viewport would leave the
    // panel's art resampled (`UIScale::centered_origin`).
    const float panel_x = farlands::ui::ui_scale::centered_origin(
        static_cast<float>(extent.width), static_cast<float>(kPanelWidth), scale);
    const float panel_y = farlands::ui::ui_scale::centered_origin(
        static_cast<float>(extent.height), static_cast<float>(kPanelHeight), scale);

    // The panel, in the game's own background brown rather than its art: the UI pass has one gui
    // texture and it is the inventory's.
    ui_.add_rect(panel_x, panel_y, width, height, UiColour{198, 168, 118, 255});
    ui_.add_rect(panel_x, panel_y, width, 2.0f * scale, UiColour{60, 44, 24, 255});

    for (int32_t cell = 0; cell < kCellCount; ++cell) {
        const float x = panel_x + static_cast<float>(cell_x(cell)) * scale;
        const float y = panel_y + static_cast<float>(cell_y(cell)) * scale;
        const float side = static_cast<float>(kCellSize) * scale;
        ui_.add_rect(x, y, side, side, UiColour{139, 139, 139, 255});
        ui_.add_rect(x + scale, y + scale, side - 2.0f * scale, side - 2.0f * scale,
                     UiColour{78, 78, 78, 255});
        draw_stack(table_cells_[static_cast<size_t>(cell)], x, y, side, scale);
    }

    const float out_x = panel_x + static_cast<float>(kOutX) * scale;
    const float out_y = panel_y + static_cast<float>(kOutY) * scale;
    const float out_side = static_cast<float>(kOutSize) * scale;
    ui_.add_rect(out_x, out_y, out_side, out_side, UiColour{139, 139, 139, 255});
    ui_.add_rect(out_x + scale, out_y + scale, out_side - 2.0f * scale, out_side - 2.0f * scale,
                 UiColour{78, 78, 78, 255});
    draw_stack(table_result_, out_x, out_y, out_side, scale);
}

} // namespace detail
} // namespace vk1
