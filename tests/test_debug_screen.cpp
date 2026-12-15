#include "doctest.h"

#include "ui/debug_screen.hpp"

#include <string>

using farlands::ui::debug_screen::Section;

TEST_CASE("debug screen: the three sections keep the game's order") {
    CHECK(farlands::ui::debug_screen::kSectionCount == 3);
    CHECK(std::string(farlands::ui::debug_screen::section_name(Section::kGeneral)) == "GENERAL");
    CHECK(std::string(farlands::ui::debug_screen::section_name(Section::kPerformance)) ==
          "PERFORMANCE");
    CHECK(std::string(farlands::ui::debug_screen::section_name(Section::kSpecs)) == "SPECS");
    // GENERAL and PERFORMANCE share the left column; SPECS is the right one.
    CHECK(farlands::ui::debug_screen::row_count(Section::kGeneral) == 7);
    CHECK(farlands::ui::debug_screen::row_count(Section::kPerformance) == 7);
    CHECK(farlands::ui::debug_screen::row_count(Section::kSpecs) == 3);
}

TEST_CASE("debug screen: a row is a label and its reading, in a fixed order") {
    using namespace farlands::ui::debug_screen;
    CHECK(std::string(row_label(Section::kGeneral, 0)) == "FPS");
    CHECK(std::string(row_label(Section::kGeneral, 1)) == "XYZ");
    CHECK(std::string(row_label(Section::kGeneral, 2)) == "Speed");
    CHECK(std::string(row_label(Section::kGeneral, 6)) == "Chunks");
    CHECK(std::string(row_label(Section::kPerformance, 0)) == "Frame");
    CHECK(std::string(row_label(Section::kPerformance, 4)) == "Mem");
    CHECK(std::string(row_label(Section::kPerformance, 6)) == "Surfaces");
    CHECK(std::string(row_label(Section::kSpecs, 0)) == "Version");
    CHECK(std::string(row_label(Section::kSpecs, 2)) == "Seed");
    // Off either end is empty rather than the neighbour's label.
    CHECK(std::string(row_label(Section::kGeneral, -1)).empty());
    CHECK(std::string(row_label(Section::kGeneral, kGeneralRowCount)).empty());
    CHECK(std::string(row_label(Section::kCount, 0)).empty());
    CHECK(format_row("FPS", "60") == "FPS: 60");
    // A reading the run does not have is a dash, not a bare colon.
    CHECK(format_row("Biome", "") == "Biome: -");
}

TEST_CASE("debug screen: the layout is the margin and the two columns") {
    using namespace farlands::ui::debug_screen;
    CHECK(kMarginUnits == 4.0f);
    const Placement p = place(1152.0f, 3.0f, 16.0f);
    CHECK(p.left_x == 12.0f);
    CHECK(p.right_x == 1152.0f - 12.0f);
    CHECK(p.top_y == 12.0f);
    // One line a row: the pitch is the font's own line height, with no extra air.
    CHECK(p.line_pitch == 16.0f);
    // A window narrower than two margins still has its right column left of its left one; the
    // caller drops the panel in that case rather than drawing a crossed column.
    const Placement narrow = place(4.0f, 1.0f, 16.0f);
    CHECK(narrow.right_x == 0.0f);
}
