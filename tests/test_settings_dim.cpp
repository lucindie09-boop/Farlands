// Brief 49's rules: the merged settings page's structure and the dimming table, from the
// game's own `settings_areas()` and `tag_needs` relations. Plain keys and numbers, no screen.

#include "doctest.h"

// Before doctest's stringification of a string_view: the same order test_settings_pages.cpp
// uses, because MSVC's <string_view> needs <ostream> to have been seen.
#include <ostream>
#include <string>
#include <string_view>

#include "ui/settings_categories.hpp"
#include "ui/settings_dim.hpp"
#include "ui/settings_table.hpp"

namespace categories = farlands::ui::categories;
namespace dim = farlands::ui::dim;
namespace table = farlands::ui::table;

namespace {

// The page's rows, one by one, so a test can ask for a key without knowing a category.
const farlands::ui::Row* find_row(std::string_view key) {
    const int32_t rows = categories::row_count(categories::kCategories,
                                               categories::kCategoryCount);
    for (int32_t i = 0; i < rows; ++i) {
        const farlands::ui::Row* row =
            categories::row_at(categories::kCategories, categories::kCategoryCount, i);
        if (row != nullptr && row->key == key) return row;
    }
    return nullptr;
}

// A parent switch's state, by key: on when the row is a toggle that is on or a number that is
// not zero. A key the page does not hold is on, which is the header's rule.
bool parent_on(std::string_view key, const char* const* off_keys, int count) {
    for (int i = 0; i < count; ++i) {
        if (key == off_keys[i]) return false;
    }
    return true;
}

}  // namespace

TEST_CASE("the merged page has the game's six areas, in its order, with the rows joined") {
    // General, Block Outline, Crosshair, Sky (with Lighting's rows), Render, Advanced
    // Rendering (with its Light, Image and Level of Detail lists).
    CHECK(categories::kCategoryCount == 6);
    CHECK(categories::kCategories[0].title == "General");
    CHECK(categories::kCategories[1].title == "Block Outline");
    CHECK(categories::kCategories[2].title == "Crosshair");
    CHECK(categories::kCategories[3].title == "Sky");
    CHECK(categories::kCategories[4].title == "Render");
    CHECK(categories::kCategories[5].title == "Advanced Rendering");

    // 4 + 15 + 16 + 10 + 6 + 12 rows. General's two sections are one heading, so the page is
    // shorter than the six pages it replaces by six title lines and five page breaks.
    CHECK(categories::rows_of(categories::kCategories[0]) == 4);
    CHECK(categories::rows_of(categories::kCategories[1]) == 15);
    CHECK(categories::rows_of(categories::kCategories[2]) == 16);
    CHECK(categories::rows_of(categories::kCategories[3]) == 10);
    CHECK(categories::rows_of(categories::kCategories[4]) == 6);
    CHECK(categories::rows_of(categories::kCategories[5]) == 12);
    CHECK(categories::row_count(categories::kCategories, categories::kCategoryCount) == 63);

    // The first row of each category, by the key the table's page held.
    CHECK(categories::row_at(categories::kCategories, categories::kCategoryCount, 0)->key ==
          "scale");
    CHECK(categories::row_at(categories::kCategories, categories::kCategoryCount, 4)->key ==
          "outline_enabled");
    CHECK(categories::row_at(categories::kCategories, categories::kCategoryCount, 19)->key ==
          "cross_enabled");
    CHECK(categories::row_at(categories::kCategories, categories::kCategoryCount, 35)->key ==
          "godrays");
    CHECK(categories::row_at(categories::kCategories, categories::kCategoryCount, 45)->key ==
          "fog_mode");
    CHECK(categories::row_at(categories::kCategories, categories::kCategoryCount, 51)->key ==
          "day_sky_color");
    CHECK(categories::row_at(categories::kCategories, categories::kCategoryCount, 62)->key ==
          "far_lod_detail_level");
    CHECK(categories::row_at(categories::kCategories, categories::kCategoryCount, 63) == nullptr);
    CHECK(categories::row_at(categories::kCategories, categories::kCategoryCount, -1) == nullptr);
}

TEST_CASE("a row keeps the cfg address of the section it came from") {
    // General's rows are two cfg sections under one heading: the scale is `gui`, the three
    // performance rows are `render`. A flattening that lost this would write `gui/distance`.
    const farlands::ui::Section* scale =
        categories::section_of(categories::kCategories[0], 0);
    CHECK(scale != nullptr);
    CHECK(scale->cfg_section == "gui");
    const farlands::ui::Section* distance =
        categories::section_of(categories::kCategories[0], 1);
    CHECK(distance != nullptr);
    CHECK(distance->cfg_section == "render");
    // The last row of General is still the fourth row, not a fifth.
    CHECK(categories::section_of(categories::kCategories[0], 3) == distance);
    CHECK(categories::section_of(categories::kCategories[0], 4) == nullptr);
    // The next category starts its own run: Block Outline's first row is `gui`.
    CHECK(categories::section_of(categories::kCategories[1], 0)->cfg_section == "gui");
}

TEST_CASE("a heading takes a line and the rows fill the game's columns") {
    // General: one heading line, then four rows on two lines, row-major.
    CHECK(categories::heading_line(categories::kCategories, 6, 0) == 0);
    CHECK(categories::heading_line(categories::kCategories, 6, 1) == 3);
    CHECK(categories::heading_line(categories::kCategories, 6, 2) == 12);
    CHECK(categories::heading_line(categories::kCategories, 6, 3) == 22);
    CHECK(categories::heading_line(categories::kCategories, 6, 4) == 28);
    CHECK(categories::heading_line(categories::kCategories, 6, 5) == 32);
    // 3 + 9 + 10 + 6 + 4 + 7 lines: Block Outline's eight left rows and seven right rows share
    // nine lines, Crosshair's two lists ten, and Advanced Rendering's twelve rows six.
    CHECK(categories::line_count(categories::kCategories, 6) == 39);

    // General's four rows: (1,0) (1,1) (2,0) (2,1).
    CHECK(categories::place_of(categories::kCategories, 5, 0).line == 1);
    CHECK(categories::place_of(categories::kCategories, 5, 1).column == 1);
    CHECK(categories::place_of(categories::kCategories, 5, 2).line == 2);

    // Block Outline fills its left column first, then its right: the game's pairing.
    const categories::Place outline_first = categories::place_of(categories::kCategories, 5, 4);
    CHECK(outline_first.line == 4);
    CHECK(outline_first.column == 0);
    const categories::Place outline_right = categories::place_of(categories::kCategories, 5, 12);
    CHECK(outline_right.line == 4);
    CHECK(outline_right.column == 1);

    // Sky took Lighting's rows; Render still follows it.
    const categories::Place cross_first = categories::place_of(categories::kCategories, 5, 19);
    CHECK(cross_first.line == 13);
    CHECK(cross_first.column == 0);
    const categories::Place render_first = categories::place_of(categories::kCategories, 6, 45);
    CHECK(render_first.line == 29);
    CHECK(render_first.column == 0);
    // Advanced Rendering is a plain two-column run of twelve rows under its own heading.
    const categories::Place advanced_first = categories::place_of(categories::kCategories, 6, 51);
    CHECK(advanced_first.line == 33);
    CHECK(advanced_first.column == 0);
    CHECK(categories::place_of(categories::kCategories, 6, 52).column == 1);

    // And the category a page index belongs to.
    CHECK(categories::category_of(categories::kCategories, 6, 0) == 0);
    CHECK(categories::category_of(categories::kCategories, 6, 3) == 0);
    CHECK(categories::category_of(categories::kCategories, 6, 4) == 1);
    CHECK(categories::category_of(categories::kCategories, 6, 35) == 3);
    CHECK(categories::category_of(categories::kCategories, 6, 50) == 4);
    CHECK(categories::category_of(categories::kCategories, 6, 51) == 5);
    CHECK(categories::category_of(categories::kCategories, 6, 62) == 5);
    CHECK(categories::category_of(categories::kCategories, 6, 63) == -1);
}

TEST_CASE("every dimmed row names a parent the page holds, and every parent a row") {
    int32_t children = 0;
    for (const dim::Requirement& requirement : dim::kRequirements) {
        CHECK(find_row(requirement.child) != nullptr);
        CHECK(find_row(requirement.parent) != nullptr);
        ++children;
    }
    // The game's table: 8 cross rows + 6 dot rows + 4 outline + 6 outline pulse + 3 overlay
    // + 6 overlay pulse, with each pulse number listed once per parent it needs.
    CHECK(children == 33);
    CHECK(dim::kRequirementCount == 33);
    // A row with no parent is not dim, and the page has plenty of those.
    CHECK(dim::parent_count("scale") == 0);
    CHECK(dim::parent_count("cross_enabled") == 0);
    CHECK(dim::parent_count("cross_color") == 1);
    CHECK(dim::parent_count("outline_pulse_speed") == 2);
}

TEST_CASE("a row is dim when any parent it needs is off, and the dim is 0.55") {
    CHECK(dim::kAlpha == doctest::Approx(0.55f));
    const char* const cross_off[] = {"cross_enabled"};
    const char* const dot_off[] = {"dot_enabled"};

    // The cross's rows follow the cross's switch.
    CHECK_FALSE(dim::dimmed("cross_color", [](std::string_view) { return true; }));
    CHECK(dim::dimmed("cross_color", [&](std::string_view key) {
        return parent_on(key, cross_off, 1);
    }));
    // Its own switch is not dimmed by itself.
    CHECK_FALSE(dim::dimmed("cross_enabled", [&](std::string_view key) {
        return parent_on(key, cross_off, 1);
    }));
    // The dot's rows do not follow the cross's switch.
    CHECK_FALSE(dim::dimmed("dot_size", [&](std::string_view key) {
        return parent_on(key, cross_off, 1);
    }));
    CHECK(dim::dimmed("dot_size", [&](std::string_view key) {
        return parent_on(key, dot_off, 1);
    }));

    // The pulse numbers need BOTH switches: either one off is dim.
    const char* const outline_off[] = {"outline_enabled"};
    const char* const pulse_off[] = {"outline_pulse_enabled"};
    CHECK_FALSE(dim::dimmed("outline_pulse_speed", [](std::string_view) { return true; }));
    CHECK(dim::dimmed("outline_pulse_speed", [&](std::string_view key) {
        return parent_on(key, outline_off, 1);
    }));
    CHECK(dim::dimmed("outline_pulse_speed", [&](std::string_view key) {
        return parent_on(key, pulse_off, 1);
    }));
    // A row with one parent follows only that one.
    CHECK_FALSE(dim::dimmed("outline_opacity", [&](std::string_view key) {
        return parent_on(key, pulse_off, 1);
    }));
    // A row with no parent is never dim, whatever the switches say.
    CHECK_FALSE(dim::dimmed("scale", [&](std::string_view) { return false; }));
    CHECK_FALSE(dim::dimmed("outline_enabled", [&](std::string_view) { return false; }));
}

TEST_CASE("a dimmed row is still a row: the table keeps its kind, range and default") {
    // Dimming changes the drawing, not the row. A slider under an off switch keeps its range,
    // which is what lets it be set while dim.
    const farlands::ui::Row* thickness = find_row("outline_thickness");
    CHECK(thickness != nullptr);
    CHECK(thickness->kind == farlands::ui::RowKind::kSlider);
    CHECK(thickness->min_value == 0.0);
    CHECK(thickness->max_value == doctest::Approx(0.99));
    CHECK(thickness->step == doctest::Approx(0.01));
    CHECK(thickness->default_number == doctest::Approx(0.1));
    // The parent switches are toggles with their own defaults.
    const farlands::ui::Row* outline = find_row("outline_enabled");
    CHECK(outline != nullptr);
    CHECK(outline->kind == farlands::ui::RowKind::kToggle);
    CHECK(outline->default_flag);
    const farlands::ui::Row* fill = find_row("fill_enabled");
    CHECK(fill != nullptr);
    CHECK_FALSE(fill->default_flag);
}
