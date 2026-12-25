// `--brief41-demo`: the settings filter, the section rail and the Shaders page, printed with
// no window and no GPU. This used to be `run_brief41_demo` in `src/client/ui/vk_menu_search.cpp`;
// as a probe it lives in the probes binary, so the game carries no demo code.

#include "src/client/probes/probes.hpp"

#include "src/client/ui/vk_menu.hpp"
#include "src/client/ui/vk_menu_internal.hpp"
#include "src/client/ui/vk_menu_search.hpp"

#include "core/json_file.hpp"
#include "ui/settings_categories.hpp"
#include "ui/settings_jumps.hpp"
#include "ui/settings_search.hpp"
#include "ui/shaders_page.hpp"
#include "ui/tools_page.hpp"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

namespace categories = farlands::ui::categories;
namespace jumps = farlands::ui::jumps;

// The plate's halo above a section and the rail's own bound: `vk_menu_search.cpp`'s copies,
// which its lit rail and its jump still read. Duplicated rather than shared because that
// file's are anonymous-namespace state and this probe cannot reach them.
constexpr float kSectionHaloUnits = 4.0f;
constexpr int32_t kMaxRailSections = 32;

} // namespace

int run_brief41_demo() {
    // The Shaders page, from the file the game reads.
    std::string text;
    if (!VoxelEngine::json_detail::read_text_file("data/shaders.json", text)) {
        std::printf("[v1] shaders page: data/shaders.json could not be read\n");
        std::fflush(stdout);
        return 1;
    }
    farlands::ui::shaders_page::Document document;
    std::string error;
    if (!farlands::ui::shaders_page::parse(text, document, &error)) {
        std::printf("[v1] shaders page: %s\n", error.c_str());
        std::fflush(stdout);
        return 1;
    }
    farlands::ui::shaders_page::Page page;
    farlands::ui::shaders_page::build(document, page);
    std::printf("[v1] shaders page: %d kinds, %d shaders, %d rows in %d sections\n",
                static_cast<int>(document.kinds.size()),
                static_cast<int>(document.entries.size()), static_cast<int>(page.rows.size()),
                static_cast<int>(page.sections.size()));
    // The sections in the page's own order, with the row each one starts at: the page's rows are
    // laid out section by section, so the first row is the sum of the counts before it.
    int32_t first = 0;
    for (size_t i = 0; i < page.sections.size(); ++i) {
        const farlands::ui::Section& section = page.sections[i];
        std::printf("[v1] shaders page: section '%s' from row %d, %d rows\n",
                    std::string(section.title).c_str(), static_cast<int>(first),
                    static_cast<int>(section.row_count));
        first += static_cast<int32_t>(section.row_count);
    }
    for (size_t i = 0; i < page.rows.size() && i < 4; ++i) {
        const farlands::ui::Row& row = page.rows[i];
        std::printf("[v1] shaders page: row '%s' key '%s' %s\n",
                    std::string(row.label).c_str(), std::string(row.key).c_str(),
                    row.kind == farlands::ui::RowKind::kToggle ? "toggle" : "slider");
    }

    // The filter, over the Render page: the game's own substring rule, and the empty answer.
    const farlands::ui::table::Page& render = farlands::ui::table::kPages[3];
    std::vector<farlands::ui::Row> rows;
    const size_t row_count = farlands::ui::table::page_row_count(render);
    rows.reserve(row_count);
    for (size_t i = 0; i < row_count; ++i) {
        rows.push_back(*farlands::ui::table::page_row(render, i));
    }
    const farlands::ui::search::Result fog =
        farlands::ui::search::apply(rows.data(), rows.size(), "  FOG ");
    std::printf("[v1] search: '  FOG ' shows %d of %d rows on '%s'\n", fog.shown,
                static_cast<int>(rows.size()), std::string(render.title).c_str());
    for (size_t i = 0; i < rows.size(); ++i) {
        if (fog.visible[i] != 0) {
            std::printf("[v1] search: hit '%s'\n", std::string(rows[i].label).c_str());
        }
    }
    const farlands::ui::search::Result none =
        farlands::ui::search::apply(rows.data(), rows.size(), "zzz");
    std::printf("[v1] search: 'zzz' shows %d rows, no-matches plate %s\n", none.shown,
                none.nothing_matched() ? "on" : "off");

    // The rail, on the same page: its sections, the lit one at two scrolls, and a jump.
    jumps::Section sections[kMaxRailSections];
    int32_t count = 0;
    if (!jumps::sections_of(render, sections, kMaxRailSections, count)) {
        std::printf("[v1] rail: the page has more sections than the rail holds\n");
        std::fflush(stdout);
        return 1;
    }
    std::printf("[v1] rail: %d sections, rail %s\n", count,
                jumps::shown(static_cast<int32_t>(rows.size()), Menu::kVisibleRows) ? "shown"
                                                                                   : "hidden");
    for (int32_t i = 0; i < count; ++i) {
        std::printf("[v1] rail: section %d '%s' from row %d, %d rows\n", i,
                    std::string(sections[i].title).c_str(), sections[i].first_row,
                    sections[i].row_count);
    }
    std::printf("[v1] rail: lit at the top %d, lit at row 9 %d, jump to section 1 %.1f px\n",
                jumps::active(sections, count, 0), jumps::active(sections, count, 9),
                static_cast<double>(jumps::jump_offset(sections[count > 1 ? 1 : 0], kRowAdvance,
                                                       kSectionHaloUnits)));

    // The merged page's rail: seven categories, the seventh V1's own.
    std::printf("[v1] merged page: %d categories, %d rows, %d lines\n", kSettingsCategoryCount,
                kSettingsRowCount,
                categories::line_count(kSettingsCategories, kSettingsCategoryCount));
    for (int32_t i = 0; i < kSettingsCategoryCount; ++i) {
        std::printf("[v1] merged page: category %d '%s' heading line %d, %d rows\n", i,
                    std::string(kSettingsCategories[i].title).c_str(),
                    categories::heading_line(kSettingsCategories, kSettingsCategoryCount,
                                             static_cast<size_t>(i)),
                    categories::rows_of(kSettingsCategories[i]));
    }

    // The Tools page: four rows, and the two makers this build does not have say so.
    std::printf("[v1] tools page: %d rows, %d available\n",
                static_cast<int>(farlands::ui::tools_page::kEntryCount),
                static_cast<int>(farlands::ui::tools_page::available_count()));
    for (int32_t i = 0; i < farlands::ui::tools_page::kEntryCount; ++i) {
        const farlands::ui::tools_page::Entry& entry = farlands::ui::tools_page::kEntries[i];
        std::printf("[v1] tools page: '%s' key '%s' %s -- %s\n", entry.label, entry.key,
                    entry.available ? "opens" : "refused", entry.answer);
    }
    std::fflush(stdout);
    return 0;
}

} // namespace detail
} // namespace vk1
