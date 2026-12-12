#ifndef FARLANDS_UI_SETTINGS_CATEGORIES_HPP
#define FARLANDS_UI_SETTINGS_CATEGORIES_HPP

// -----------------------------------------------------------------------------
// The settings page's structure, without a screen.
//
// The game's half is `SettingsMenu::settings_areas()`
// (`src/godot_bindings/settings_menu_pages.cpp:109-140`): ONE scrolling page whose six areas
// each become a category heading followed by that area's rows, laid into a two-column grid.
// A category is not a page: the rail lists the categories, the wheel scrolls the one page, and
// a heading is just another line inside it.
//
// A category here is a list of the table's own sections, because a section owns the `cfg`
// prefix its rows are stored under and two rows of one heading can live under different
// prefixes: General's "Interface" row is `gui/scale` while its "Performance" rows are
// `render/*`. Flattening them into one `Section` would write the wrong address for one half,
// so a category points at the sections and reads through them.
//
// The categories are the game's own pages, in `settings_areas()` order:
//
//   General, Block Outline, Crosshair, Sky, Lighting, Render
//
// `Sky` and `Lighting` are one area in the game (its ten rows are split across `[render]` and
// `[lighting]`); they are two headings here because the table's Lighting section is a separate
// page today. The game's sixth area, "Advanced Rendering" (ground light, ambient occlusion,
// image tone and the level-of-detail ladder), has no rows in this table yet, so it is not
// listed: a heading with nothing under it would be a divider, not a category.
//
// The rows are laid out two to a line, filling row-major, which is the game's `columns = 2`.
// A heading takes a whole line, and each category starts again in the left column.
// -----------------------------------------------------------------------------

#include "ui/settings_table.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace farlands::ui::categories {

using farlands::ui::Section;

// One heading and the table sections its rows come from.
struct Category {
    std::string_view title;
    const Section* const* parts = nullptr;
    size_t part_count = 0;
};

// General: the game's `build_general_sections()` is two `cfg` sections under one heading.
inline constexpr const Section* kGeneralParts[] = {&table::kGeneralSections[0],
                                                   &table::kGeneralSections[1]};
inline constexpr const Section* kOutlineParts[] = {&table::kOutlineSections[0]};
inline constexpr const Section* kCrosshairParts[] = {&table::kCrosshairSections[0]};
inline constexpr const Section* kSkyParts[] = {&table::kSkySections[0]};
inline constexpr const Section* kLightingParts[] = {&table::kLightingSections[0]};
inline constexpr const Section* kRenderParts[] = {&table::kRenderSections[0],
                                                  &table::kRenderSections[1]};

inline constexpr Category kCategories[] = {
    {"General", kGeneralParts, sizeof(kGeneralParts) / sizeof(kGeneralParts[0])},
    {"Block Outline", kOutlineParts, sizeof(kOutlineParts) / sizeof(kOutlineParts[0])},
    {"Crosshair", kCrosshairParts, sizeof(kCrosshairParts) / sizeof(kCrosshairParts[0])},
    {"Sky", kSkyParts, sizeof(kSkyParts) / sizeof(kSkyParts[0])},
    {"Lighting", kLightingParts, sizeof(kLightingParts) / sizeof(kLightingParts[0])},
    {"Render", kRenderParts, sizeof(kRenderParts) / sizeof(kRenderParts[0])},
};

inline constexpr size_t kCategoryCount = sizeof(kCategories) / sizeof(kCategories[0]);

// How many rows one category draws.
[[nodiscard]] constexpr int32_t rows_of(const Category& category) {
    int32_t total = 0;
    for (size_t i = 0; i < category.part_count; ++i) {
        total += static_cast<int32_t>(category.parts[i]->row_count);
    }
    return total;
}

// The row at `index` inside one category, or nullptr past its end.
[[nodiscard]] constexpr const Row* row_of(const Category& category, int32_t index) {
    if (index < 0) return nullptr;
    for (size_t i = 0; i < category.part_count; ++i) {
        const Section& part = *category.parts[i];
        if (index < static_cast<int32_t>(part.row_count)) {
            return &part.rows[index];
        }
        index -= static_cast<int32_t>(part.row_count);
    }
    return nullptr;
}

// The section that owns the row at `index`: the row's `cfg` address. Null past the end.
[[nodiscard]] constexpr const Section* section_of(const Category& category, int32_t index) {
    if (index < 0) return nullptr;
    for (size_t i = 0; i < category.part_count; ++i) {
        const Section& part = *category.parts[i];
        if (index < static_cast<int32_t>(part.row_count)) return &part;
        index -= static_cast<int32_t>(part.row_count);
    }
    return nullptr;
}

// Every row of every category, with the category it belongs to.
[[nodiscard]] constexpr int32_t row_count(const Category* list, size_t count) {
    int32_t total = 0;
    for (size_t i = 0; i < count; ++i) {
        total += rows_of(list[i]);
    }
    return total;
}

// The row at a page index: the categories are contiguous runs, in order.
[[nodiscard]] constexpr const Row* row_at(const Category* list, size_t count, int32_t index) {
    if (index < 0) return nullptr;
    for (size_t i = 0; i < count; ++i) {
        const int32_t here = rows_of(list[i]);
        if (index < here) return row_of(list[i], index);
        index -= here;
    }
    return nullptr;
}

// First page index of a category's rows, or the page's row count past the last category.
[[nodiscard]] constexpr int32_t first_row(const Category* list, size_t count, size_t which) {
    int32_t first = 0;
    for (size_t i = 0; i < count && i < which; ++i) {
        first += rows_of(list[i]);
    }
    return first;
}

// ---- The body's line grid ------------------------------------------------

// Where a row sits in the body: the line it shares with at most one other row (`column` 0 on
// the left, 1 on the right). A category heading takes the line before its first pair, so the
// line of a row is its heading's line, plus one, plus half its index.
struct Place {
    int32_t line = 0;
    int32_t column = 0;
};

// The line a category's heading sits on.
[[nodiscard]] constexpr int32_t heading_line(const Category* list, size_t count, size_t which) {
    int32_t line = 0;
    for (size_t i = 0; i < count && i < which; ++i) {
        line += 1 + (rows_of(list[i]) + 1) / 2;
    }
    return line;
}

// How many lines the whole page occupies: one heading a category, then a line a row pair.
[[nodiscard]] constexpr int32_t line_count(const Category* list, size_t count) {
    int32_t lines = 0;
    for (size_t i = 0; i < count; ++i) {
        lines += 1 + (rows_of(list[i]) + 1) / 2;
    }
    return lines;
}

// The place of one row, by page index. A row past the end has no place: the last line.
[[nodiscard]] constexpr Place place_of(const Category* list, size_t count, int32_t index) {
    Place place;
    if (index < 0) return place;
    int32_t line = 0;
    int32_t seen = 0;
    for (size_t i = 0; i < count; ++i) {
        const int32_t here = rows_of(list[i]);
        if (index < seen + here) {
            const int32_t within = index - seen;
            place.line = line + 1 + within / 2;
            place.column = within % 2;
            return place;
        }
        seen += here;
        line += 1 + (here + 1) / 2;
    }
    place.line = line > 0 ? line - 1 : 0;
    return place;
}

// The category a page index belongs to, or -1.
[[nodiscard]] constexpr int32_t category_of(const Category* list, size_t count, int32_t index) {
    if (index < 0) return -1;
    int32_t seen = 0;
    for (size_t i = 0; i < count; ++i) {
        seen += rows_of(list[i]);
        if (index < seen) return static_cast<int32_t>(i);
    }
    return -1;
}

}  // namespace farlands::ui::categories

#endif  // FARLANDS_UI_SETTINGS_CATEGORIES_HPP
