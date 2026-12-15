#pragma once

// The crafting table's 3x3 grid and its output cell, in the game's own atlas units.
//
// `assets/textures/gui/crafting_table.png` is 218x205 texels: a 3x3 grid of 18-texel cells on a
// 21-texel pitch (the 3-texel gap is the cells' own outline), the first cell at 48,14, and the
// output cell at 143,31, 26 texels across so it is bigger than an input cell.
//
// The numbers were the native `CraftingTableMenu`'s, and the class keeps them: it names these
// instead, so a screen that draws the grid and a screen that hit-tests it cannot drift apart.
// V1 draws the same grid, so the rule lives here rather than in a Godot header.

#include <cstdint>

namespace farlands::ui::crafting_table_layout {

inline constexpr int32_t kCells = 3;
inline constexpr int32_t kCellCount = kCells * kCells;

// The panel the grid sits on, which is also the texture's own size.
inline constexpr int32_t kPanelWidth = 218;
inline constexpr int32_t kPanelHeight = 205;

// The first input cell, the step between cells, and one cell's own width: 18 of art inside a
// 21-unit pitch.
inline constexpr int32_t kFirstX = 48;
inline constexpr int32_t kFirstY = 14;
inline constexpr int32_t kPitch = 21;
inline constexpr int32_t kCellSize = 18;

// The output cell: larger than an input cell, and to the grid's right.
inline constexpr int32_t kOutX = 143;
inline constexpr int32_t kOutY = 31;
inline constexpr int32_t kOutSize = 26;

// The 36 inventory slots the same panel carries: the pack's three rows of nine from
// kMainGridTop, the hotbar's row at kHotbarTop, every cell kSlotSizePx across inside a
// kSlotPitch step -- the game's `slot_screen_rect` constants (crafting_table_menu.hpp).
// The gap between two cells belongs to neither, so a click there is a miss.
inline constexpr int32_t kGridLeft = 16;
inline constexpr int32_t kSlotPitch = kPitch;
inline constexpr int32_t kSlotSizePx = kCellSize;
inline constexpr int32_t kMainGridTop = 103;
inline constexpr int32_t kHotbarTop = 171;
inline constexpr int32_t kHotbarSize = 9;
inline constexpr int32_t kInventorySize = 27;
inline constexpr int32_t kTotalSlots = kHotbarSize + kInventorySize;

// Slot `index`'s top-left in panel units: 0..8 is the hotbar row, the rest the pack's
// three rows above it (the game's own numbering, which the inventory screen shares).
[[nodiscard]] constexpr int32_t slot_x(int32_t index) {
    return kGridLeft + (index % kHotbarSize) * kSlotPitch;
}
[[nodiscard]] constexpr int32_t slot_y(int32_t index) {
    return index < kHotbarSize
               ? kHotbarTop
               : kMainGridTop + ((index - kHotbarSize) / kHotbarSize) * kSlotPitch;
}
// The slot under a panel-unit point, or -1. The cells are hit-tested by their own 18-unit
// boxes, the same rectangles `slot_screen_rect` returns.
[[nodiscard]] constexpr int32_t slot_at(double x, double y) {
    for (int32_t i = 0; i < kTotalSlots; ++i) {
        if (x >= slot_x(i) && x < slot_x(i) + kSlotSizePx && y >= slot_y(i) &&
            y < slot_y(i) + kSlotSizePx) {
            return i;
        }
    }
    return -1;
}

// A cell's atlas x and y, row-major from the top left.
[[nodiscard]] constexpr int32_t cell_x(int32_t index) {
    return kFirstX + (index % kCells) * kPitch;
}
[[nodiscard]] constexpr int32_t cell_y(int32_t index) {
    return kFirstY + (index / kCells) * kPitch;
}

// The cell the cursor is over, or -1. `x` and `y` are in panel units from the panel's top left.
// The game's hit test is the cell's own 18-unit box (`craft_slot_rect`), so the outline gap
// between two cells is a miss, not part of either.
[[nodiscard]] constexpr int32_t cell_at(double x, double y) {
    const double local_x = x - static_cast<double>(kFirstX);
    const double local_y = y - static_cast<double>(kFirstY);
    if (local_x < 0.0 || local_y < 0.0) return -1;
    const auto column = static_cast<int32_t>(local_x / static_cast<double>(kPitch));
    const auto row = static_cast<int32_t>(local_y / static_cast<double>(kPitch));
    if (column >= kCells || row >= kCells) return -1;
    if (local_x - column * kPitch >= kCellSize ||
        local_y - row * kPitch >= kCellSize) {
        return -1;
    }
    return row * kCells + column;
}

} // namespace farlands::ui::crafting_table_layout
