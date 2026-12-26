#pragma once

// The settings screen as a list of pages, each a list of sections of rows.
//
// This header is the join between the per-page tables (`settings_table_general.hpp`,
// `_render.hpp`, `_controls.hpp`) and a screen that draws them: the pages are the game's
// own and their order is the order the pause menu opens them in.
//
// Nothing here knows about Godot, and nothing here draws. A client that is not the engine
// -- V1 today -- reads `kPages`, gets every row with its key, label, kind, range and
// default, and draws or stores it itself. That is the whole point: the game's settings
// used to exist only as widgets built inside `src/godot_bindings`, so no other client
// could list them without the engine.
//
// What is NOT here, and where it went:
// - the Shaders page's parameter rows, which are built from a shader's own parameter
//   definition at run time (`SettingsMenu::build_shader_param_rows`), so they are data
//   from a shader file and not a fixed table;
// - the pause column, the tools page and the skin/block makers, which are buttons and
//   panels, not settings with values;
// - every codec section, hint label and preview widget: page chrome, not a row.

#include "ui/settings_schema.hpp"
#include "ui/settings_table_advanced.hpp"
#include "ui/settings_table_controls.hpp"
#include "ui/settings_table_general.hpp"
#include "ui/settings_table_render.hpp"

#include <cstddef>

namespace farlands::ui::table {

// The two `gui` sections as one page. A page holds a contiguous run of sections, so this
// is a copy of the two rather than a second declaration of their rows.
inline constexpr Section kGuiSections[] = {kCrosshairSections[0], kOutlineSections[0]};

// One page of the settings screen.
struct Page {
    std::string_view title;
    const Section* sections = nullptr;
    size_t section_count = 0;
};

// The game's pages, in the order the pause menu lists them. The titles are the pause
// column's own words for them.
inline constexpr Page kPages[] = {
    {"General", kGeneralSections, sizeof(kGeneralSections) / sizeof(kGeneralSections[0])},
    {"Sky", kSkySections, sizeof(kSkySections) / sizeof(kSkySections[0])},
    {"Lighting", kLightingSections, sizeof(kLightingSections) / sizeof(kLightingSections[0])},
    {"Render", kRenderSections, kRenderSectionCount},
    {"Controls", kControlSections, sizeof(kControlSections) / sizeof(kControlSections[0])},
    {"Gui", kGuiSections, sizeof(kGuiSections) / sizeof(kGuiSections[0])},
};

inline constexpr size_t kPageCount = sizeof(kPages) / sizeof(kPages[0]);

// How many rows a page draws.
[[nodiscard]] constexpr size_t page_row_count(const Page& page) {
    size_t total = 0;
    for (size_t i = 0; i < page.section_count; ++i) {
        total += page.sections[i].row_count;
    }
    return total;
}

// The row at `index` in a page's flattened order, or nullptr past its end.
[[nodiscard]] constexpr const Row* page_row(const Page& page, size_t index) {
    for (size_t i = 0; i < page.section_count; ++i) {
        const Section& section = page.sections[i];
        if (index < section.row_count) {
            return &section.rows[index];
        }
        index -= section.row_count;
    }
    return nullptr;
}

} // namespace farlands::ui::table
