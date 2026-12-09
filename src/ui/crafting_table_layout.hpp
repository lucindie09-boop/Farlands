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

// A cell's atlas x and y, row-major from the top left.
[[nodiscard]] constexpr int32_t cell_x(int32_t index) {
    return kFirstX + (index % kCells) * kPitch;
}
[[nodiscard]] constexpr int32_t cell_y(int32_t index) {
    return kFirstY + (index / kCells) * kPitch;
}

// The cell the cursor is over, or -1. `x` and `y` are in panel units from the panel's top left,
// and the pitch is the cell's rectangle: the outline belongs to the cell it leads into.
[[nodiscard]] constexpr int32_t cell_at(double x, double y) {
    const double local_x = x - static_cast<double>(kFirstX);
    const double local_y = y - static_cast<double>(kFirstY);
    if (local_x < 0.0 || local_y < 0.0) return -1;
    const auto column = static_cast<int32_t>(local_x / static_cast<double>(kPitch));
    const auto row = static_cast<int32_t>(local_y / static_cast<double>(kPitch));
    if (column >= kCells || row >= kCells) return -1;
    return row * kCells + column;
}

} // namespace farlands::ui::crafting_table_layout
