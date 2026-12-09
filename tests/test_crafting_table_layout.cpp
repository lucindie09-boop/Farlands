// The crafting table's grid geometry: the 3x3 cells, their pitch, the output cell, and the hit
// test both screens use.

#include "doctest.h"

#include "ui/crafting_table_layout.hpp"

using farlands::ui::crafting_table_layout::cell_at;
using farlands::ui::crafting_table_layout::cell_x;
using farlands::ui::crafting_table_layout::cell_y;

TEST_CASE("the table's grid is 3 by 3, row-major from 48,14 on a 21 pitch") {
    CHECK(farlands::ui::crafting_table_layout::kCells == 3);
    CHECK(farlands::ui::crafting_table_layout::kCellCount == 9);

    CHECK(cell_x(0) == 48);
    CHECK(cell_y(0) == 14);
    CHECK(cell_x(2) == 90);
    CHECK(cell_y(2) == 14);
    CHECK(cell_x(3) == 48);
    CHECK(cell_y(3) == 35);
    CHECK(cell_x(8) == 90);
    CHECK(cell_y(8) == 56);

    // No cell leaves the 218-texel panel: 90 + 18 is the last column's right edge.
    CHECK(cell_x(8) + farlands::ui::crafting_table_layout::kCellSize == 108);
    CHECK(farlands::ui::crafting_table_layout::kOutX
              + farlands::ui::crafting_table_layout::kOutSize
          < farlands::ui::crafting_table_layout::kPanelWidth);
}

TEST_CASE("the output cell is to the grid's right and bigger than an input cell") {
    CHECK(farlands::ui::crafting_table_layout::kOutX > cell_x(8));
    CHECK(farlands::ui::crafting_table_layout::kOutSize
          > farlands::ui::crafting_table_layout::kCellSize);
}

TEST_CASE("a point names the cell under it, and nothing outside the grid") {
    CHECK(cell_at(48.0, 14.0) == 0);
    CHECK(cell_at(50.0, 16.0) == 0);
    // One pitch on is the next column, and one row down is three cells on.
    CHECK(cell_at(69.0, 14.0) == 1);
    CHECK(cell_at(48.0, 35.0) == 3);
    CHECK(cell_at(100.0, 70.0) == 8);
    // Right of the grid, above it, and below it are none of the cells.
    CHECK(cell_at(111.0, 20.0) == -1);
    CHECK(cell_at(20.0, 10.0) == -1);
    CHECK(cell_at(60.0, 100.0) == -1);
}
