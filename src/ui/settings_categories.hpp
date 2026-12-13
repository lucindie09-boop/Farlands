#ifndef FARLANDS_UI_SETTINGS_CATEGORIES_HPP
#define FARLANDS_UI_SETTINGS_CATEGORIES_HPP

// -----------------------------------------------------------------------------
// The settings page's structure, without a screen.
//
// The game's half is `SettingsMenu::settings_areas()`
// (`src/godot_bindings/settings_menu_pages.cpp:112-136`): ONE scrolling page whose six areas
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
// The categories are the game's own areas, in `settings_areas()` order:
//
//   General, Block Outline, Crosshair, Sky, Render, Advanced Rendering
//
// `Sky` is one area in the game and holds ten rows split across `[render]` and `[lighting]`
// (`build_sky_sections`, `settings_menu_graphics_page.cpp:42`), so it is one heading over two
// sections here. The game's sixth area, "Advanced Rendering"
// (`build_lighting_sections`, `settings_menu_render.cpp:261`: ground light, ambient occlusion,
// image tone, the level-of-detail ladder), is three lists under one heading -- Light, Image and
// Level of Detail -- and its rows live in `settings_table_advanced.hpp`.
//
// ---- The two columns ------------------------------------------------------
//
// The game builds the body as one grid of two columns (`columns = 2`,
// `settings_menu_frame.cpp:75`), so a plain category fills row-major: row 0 left, row 1 right,
// row 2 left. General is that shape -- GUI Scale | Render Distance on one line.
//
// A category made of TWO lists is different: the game interleaves them before the grid sees
// them (`interleave(outline_rows, fill_rows)`, `settings_menu_pages_sections.cpp:306`;
// `interleave(cross_rows, dot_rows)`, `:144`), so the first list fills the left column and the
// second fills the right, one list row beside the other. Block Outline is `Show Outline` on
// the left and `Show Overlay` on the right, not `Outline Colour` beside it. `Category::split`
// is where that second list starts; without it the category fills row-major.
// -----------------------------------------------------------------------------

#include "ui/settings_table.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace farlands::ui::categories {

using farlands::ui::Section;

// One heading and the table sections its rows come from. `split` is the index of the first row
// of the category's second list: rows before it take the left column, rows from it the right.
// Zero means no second list, so the rows fill the two columns in order.
struct Category {
    std::string_view title;
    const Section* const* parts = nullptr;
    size_t part_count = 0;
    int32_t split = 0;
};

// General: the game's `build_general_sections()` is two `cfg` sections under one heading.
inline constexpr const Section* kGeneralParts[] = {&table::kGeneralSections[0],
                                                   &table::kGeneralSections[1]};
inline constexpr const Section* kOutlineParts[] = {&table::kOutlineSections[0]};
inline constexpr const Section* kCrosshairParts[] = {&table::kCrosshairSections[0]};
// The game's Sky area: the god rays and the cloud knobs under `[render]`, then the six sky and
// cloud colours and the two cloud numbers under `[lighting]`.
inline constexpr const Section* kSkyParts[] = {&table::kSkySections[0],
                                               &table::kLightingSections[0]};
inline constexpr const Section* kRenderParts[] = {&table::kRenderSections[0],
                                                  &table::kRenderSections[1]};
// The game's Advanced Rendering area: its three lists, in the page's own order.
inline constexpr const Section* kAdvancedParts[] = {&table::kAdvancedLightSections[0],
                                                    &table::kAdvancedImageSections[0],
                                                    &table::kAdvancedLodSections[0]};

// The two split points, from the lengths of the game's own lists: `outline_pairs` holds eight
// rows and `fill_pairs` seven (`settings_menu_pages_sections.cpp:286-296`); `cross_pairs` nine
// and `dot_pairs` seven (`:104-116`).
inline constexpr int32_t kOutlineSplit = 8;
inline constexpr int32_t kCrosshairSplit = 9;

inline constexpr Category kCategories[] = {
    {"General", kGeneralParts, sizeof(kGeneralParts) / sizeof(kGeneralParts[0])},
    {"Block Outline", kOutlineParts, sizeof(kOutlineParts) / sizeof(kOutlineParts[0]),
     kOutlineSplit},
    {"Crosshair", kCrosshairParts, sizeof(kCrosshairParts) / sizeof(kCrosshairParts[0]),
     kCrosshairSplit},
    {"Sky", kSkyParts, sizeof(kSkyParts) / sizeof(kSkyParts[0])},
    {"Render", kRenderParts, sizeof(kRenderParts) / sizeof(kRenderParts[0])},
    // The game's sixth area. No split: its three lists are one row-major run of fifteen rows.
    {"Advanced Rendering", kAdvancedParts, sizeof(kAdvancedParts) / sizeof(kAdvancedParts[0])},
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
// line of a row is its heading's line, plus one, plus its own index in its column.
struct Place {
    int32_t line = 0;
    int32_t column = 0;
};

// The lines a category occupies: the heading's line, then one a pair of rows. A split category
// is as tall as its longer list, because both lists start on the heading's next line.
[[nodiscard]] constexpr int32_t lines_of(const Category& category) {
    const int32_t rows = rows_of(category);
    const int32_t split = category.split > 0 && category.split <= rows ? category.split : 0;
    if (split > 0) {
        const int32_t right = rows - split;
        return 1 + (split > right ? split : right);
    }
    return 1 + (rows + 1) / 2;
}

// The line a category's heading sits on.
[[nodiscard]] constexpr int32_t heading_line(const Category* list, size_t count, size_t which) {
    int32_t line = 0;
    for (size_t i = 0; i < count && i < which; ++i) {
        line += lines_of(list[i]);
    }
    return line;
}

// How many lines the whole page occupies: one heading a category, then a line a row pair.
[[nodiscard]] constexpr int32_t line_count(const Category* list, size_t count) {
    int32_t lines = 0;
    for (size_t i = 0; i < count; ++i) {
        lines += lines_of(list[i]);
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
            const int32_t split =
                list[i].split > 0 && list[i].split <= here ? list[i].split : 0;
            if (split == 0) {
                place.line = line + 1 + within / 2;
                place.column = within % 2;
            } else if (within < split) {
                place.line = line + 1 + within;
                place.column = 0;
            } else {
                place.line = line + 1 + (within - split);
                place.column = 1;
            }
            return place;
        }
        seen += here;
        line += lines_of(list[i]);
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
