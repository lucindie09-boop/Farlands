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
    CHECK(farlands::ui::debug_screen::row_count(Section::kSpecs) == 4);
}

TEST_CASE("debug screen: a row is a label and its reading, in a fixed order") {
    using namespace farlands::ui::debug_screen;
    CHECK(std::string(row_label(Section::kGeneral, 0)) == "FPS");
    CHECK(std::string(row_label(Section::kGeneral, 1)) == "XYZ");
    CHECK(std::string(row_label(Section::kGeneral, 2)) == "Speed");
    CHECK(std::string(row_label(Section::kGeneral, 5)) == "Entities");
    CHECK(std::string(row_label(Section::kGeneral, 6)) == "RD");
    CHECK(std::string(row_label(Section::kPerformance, 0)) == "Frame");
    CHECK(std::string(row_label(Section::kPerformance, 1)) == "CPU time");
    CHECK(std::string(row_label(Section::kPerformance, 2)) == "GPU time");
    CHECK(std::string(row_label(Section::kPerformance, 3)) == "CPU");
    CHECK(std::string(row_label(Section::kPerformance, 4)) == "GPU");
    CHECK(std::string(row_label(Section::kPerformance, 5)) == "VRAM");
    CHECK(std::string(row_label(Section::kPerformance, 6)) == "Mem");
    CHECK(std::string(row_label(Section::kSpecs, 0)) == "CPU");
    CHECK(std::string(row_label(Section::kSpecs, 1)) == "GPU");
    CHECK(std::string(row_label(Section::kSpecs, 2)) == "RAM");
    CHECK(std::string(row_label(Section::kSpecs, 3)) == "Version");
    // Off either end is empty rather than the neighbour's label.
    CHECK(std::string(row_label(Section::kGeneral, -1)).empty());
    CHECK(std::string(row_label(Section::kGeneral, kGeneralRowCount)).empty());
    CHECK(std::string(row_label(Section::kCount, 0)).empty());
    CHECK(format_row("FPS", "60") == "FPS: 60");
    // A reading the run does not have is a dash, not a bare colon.
    CHECK(format_row("Biome", "") == "Biome: -");
    // The report page's right column mirrors each row: the value runs out to the left of its
    // name, which ends at the right wall.
    CHECK(format_row_mirrored("Mem", "512 MB") == "512 MB  Mem:");
    CHECK(format_row_mirrored("Mem", "") == "-  Mem:");
}

TEST_CASE("debug screen: the layout is the margin and the two columns") {
    using namespace farlands::ui::debug_screen;
    CHECK(kMarginUnits == 3.0f);
    CHECK(kSectionGapUnits == 5.0f);
    const Placement p = place(1152.0f, 3.0f, 16.0f);
    CHECK(p.left_x == 9.0f);
    CHECK(p.right_x == 1152.0f - 9.0f);
    CHECK(p.top_y == 9.0f);
    // One line a row: the pitch is the font's own line height, with no extra air.
    CHECK(p.line_pitch == 16.0f);
    // A window narrower than two margins still has its right column left of its left one; the
    // caller drops the panel in that case rather than drawing a crossed column.
    const Placement narrow = place(4.0f, 1.0f, 16.0f);
    CHECK(narrow.right_x == 1.0f);
    // The report page: two fixed half slots with the gap between them, the right column ending
    // at the right margin.
    const ReportPlacement r = place_report(1152.0f, 3.0f, 16.0f);
    CHECK(r.left_x == 9.0f);
    CHECK(r.right_x == 1152.0f - 9.0f);
    CHECK(r.top_y == 9.0f);
    CHECK(r.gap == 15.0f);
    CHECK(r.slot_width == (1152.0f - 18.0f - 15.0f) / 2.0f);
    CHECK(r.line_pitch == 16.0f);
}
