// The settings page's filter, its section rail and the Shaders page: the adapter half of brief 41.
//
// The rules are engine-free headers (`src/ui/settings_search.hpp`, `settings_jumps.hpp`,
// `shaders_page.hpp`); this file is what a screen needs around them -- the page's rows read through
// one place, the filter's cached answer, the rail's sections and the jump that moves the body --
// plus the headless demo that prints the same answers.
//
// The Shaders page is the one page the static table cannot hold: its rows are the file's strings,
// so they live in the menu and are appended after the last static page. Every reader of a page's
// rows goes through `page_row_at`/`page_row_count`, which is why the page can be appended without
// touching the table.

#include "tools/vk/vk_menu_search.hpp"

#include "tools/vk/vk_menu.hpp"
#include "tools/vk/vk_menu_internal.hpp"

#include "core/json_file.hpp"
#include "ui/settings_jumps.hpp"
#include "ui/tools_page.hpp"
#include "ui/settings_search.hpp"
#include "ui/shaders_page.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// The plate's halo above a section, in atlas units: the game's `kUnitSectionShadowBlur`. A jump
// stops this much short of the section so the plate stays whole, and a target inside it is the
// page's top.
constexpr float kSectionHaloUnits = 4.0f;
// The rail's own bound: a page with more sections than this is a page nobody can read anyway.
constexpr int32_t kMaxRailSections = 32;

} // namespace

const farlands::ui::Row* Menu::page_row_at(int32_t page, int32_t index) const {
    if (page == kMenuPageCount && has_shaders_page_) {
        return farlands::ui::table::page_row(shaders_page_, static_cast<size_t>(index));
    }
    return menu_row_at(page, index);
}

int32_t Menu::page_row_count(int32_t page) const {
    if (page == kMenuPageCount && has_shaders_page_) {
        return static_cast<int32_t>(farlands::ui::table::page_row_count(shaders_page_));
    }
    return menu_row_count(page);
}

int32_t Menu::page_first_value_of(int32_t page) const {
    int32_t first = 0;
    for (int32_t i = 0; i < page; ++i) {
        first += page_row_count(i);
    }
    return first;
}

const farlands::ui::table::Page* Menu::current_page() const {
    if (page_ == kMenuPageCount && has_shaders_page_) {
        return &shaders_page_;
    }
    return page_ >= 0 && page_ < kMenuPageCount ? &kMenuPages[page_] : nullptr;
}

bool Menu::load_shaders_page(const std::string& path) {
    std::string text;
    if (!VoxelEngine::json_detail::read_text_file(path, text)) {
        return false;
    }
    farlands::ui::shaders_page::Document document;
    std::string error;
    if (!farlands::ui::shaders_page::parse(text, document, &error)) {
        std::printf("[v1] settings: %s: %s\n", path.c_str(), error.c_str());
        std::fflush(stdout);
        return false;
    }
    farlands::ui::shaders_page::build(document, shaders_rows_);
    shaders_page_ = farlands::ui::shaders_page::page_of(shaders_rows_, "Shaders");
    has_shaders_page_ = true;
    // The page's values join the flat list, one a row, so `[` and `]` never move one.
    for (const farlands::ui::Row& row : shaders_rows_.rows) {
        values_.push_back(farlands::ui::default_value(row));
    }
    return true;
}

void Menu::refresh_filter() const {
    if (filter_page_ == page_ && filter_needle_ == search_) {
        return;
    }
    filter_page_ = page_;
    filter_needle_ = search_;
    // The page's rows, copied so the filter's own function can take the contiguous array it
    // wants. A row is a key, a label and a few numbers, so the copy is cheap and the rule stays
    // one function.
    std::vector<farlands::ui::Row> rows;
    const int32_t rows_here = page_row_count(page_);
    rows.reserve(static_cast<size_t>(rows_here > 0 ? rows_here : 0));
    for (int32_t i = 0; i < rows_here; ++i) {
        const farlands::ui::Row* row = page_row_at(page_, i);
        if (row != nullptr) rows.push_back(*row);
    }
    const farlands::ui::search::Result answer =
        farlands::ui::search::apply(rows.data(), rows.size(), search_);
    visible_ = answer.visible;
    visible_count_ = answer.shown;
}

void Menu::set_search(const std::string& text) {
    search_ = text;
    refresh_filter();
}

bool Menu::row_visible(int32_t index) const {
    if (index < 0) return false;
    if (search_.empty()) return true;
    refresh_filter();
    const auto at = static_cast<size_t>(index);
    return at < visible_.size() && visible_[at] != 0;
}

int32_t Menu::visible_rows() const {
    if (search_.empty()) return row_count();
    refresh_filter();
    return visible_count_;
}

int32_t Menu::section_count() const {
    const farlands::ui::table::Page* page = current_page();
    return page != nullptr ? static_cast<int32_t>(page->section_count) : 0;
}

const char* Menu::section_title(int32_t index) const {
    const farlands::ui::table::Page* page = current_page();
    if (page == nullptr || index < 0 || index >= static_cast<int32_t>(page->section_count)) {
        return "";
    }
    return page->sections[index].title.data();
}

int32_t Menu::active_section() const {
    const farlands::ui::table::Page* page = current_page();
    if (page == nullptr) return -1;
    farlands::ui::jumps::Section sections[kMaxRailSections];
    int32_t count = 0;
    if (!farlands::ui::jumps::sections_of(*page, sections, kMaxRailSections, count)) return -1;
    // The body's top edge as a row: the scroll in pixels over the row's own pitch.
    const float pitch = kRowAdvance * (scale_ > 0.0f ? scale_ : 1.0f);
    const int32_t first = pitch > 0.0f ? static_cast<int32_t>(scroll_ / pitch) : 0;
    return farlands::ui::jumps::active(sections, count, first);
}

void Menu::jump_to_section(int32_t index) {
    const farlands::ui::table::Page* page = current_page();
    if (page == nullptr) return;
    farlands::ui::jumps::Section sections[kMaxRailSections];
    int32_t count = 0;
    if (!farlands::ui::jumps::sections_of(*page, sections, kMaxRailSections, count)) return;
    if (index < 0 || index >= count) return;
    const float pitch = kRowAdvance * (scale_ > 0.0f ? scale_ : 1.0f);
    const float halo = kSectionHaloUnits * (scale_ > 0.0f ? scale_ : 1.0f);
    scroll_ = farlands::ui::jumps::jump_offset(sections[index], pitch, halo);
}

void Menu::draw_rail(UiRenderer& ui, VkExtent2D extent, float hud_scale) const {
    (void)extent;
    const int32_t count = section_count();
    if (count <= 1) return;
    const float s = scale_ > 0.0f ? scale_ : hud_scale;
    if (s <= 0.0f) return;
    const float panel_x = scale_ > 0.0f
                              ? panel_x_
                              : (static_cast<float>(extent.width) - kPanelUnitsW * s) * 0.5f;
    const float panel_y = scale_ > 0.0f
                              ? panel_y_
                              : (static_cast<float>(extent.height) - kPanelUnitsH * s) * 0.5f;
    const int32_t lit = active_section();
    // The rail is a column of plates inside the panel's left frame: 3 units wide, 10 tall, one
    // every 14 units from the first section's line.
    const float width = 3.0f * s;
    const float height = 10.0f * s;
    const float x = panel_x + 2.0f * s;
    for (int32_t i = 0; i < count; ++i) {
        const float y = panel_y + (kFirstSectionY + static_cast<float>(i) * 14.0f) * s;
        const UiColour colour = i == lit ? UiColour{235, 235, 235, 255} : kHintColour;
        ui.add_rect(x, y, width, height, colour);
    }
}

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
        first += section.row_count;
    }
    for (size_t i = 0; i < page.rows.size() && i < 4; ++i) {
        const farlands::ui::Row& row = page.rows[i];
        std::printf("[v1] shaders page: row '%s' key '%s' %s\n", row.label.data(),
                    row.key.data(), row.kind == farlands::ui::RowKind::kToggle ? "toggle" : "slider");
    }

    // The filter, over the Render page: the game's own substring rule, and the empty answer.
    const farlands::ui::table::Page& render = kMenuPages[3];
    std::vector<farlands::ui::Row> rows;
    for (size_t i = 0; i < farlands::ui::table::page_row_count(render); ++i) {
        rows.push_back(*farlands::ui::table::page_row(render, i));
    }
    const farlands::ui::search::Result fog =
        farlands::ui::search::apply(rows.data(), rows.size(), "  FOG ");
    std::printf("[v1] search: '  FOG ' shows %d of %d rows on '%s'\n", fog.shown,
                static_cast<int>(rows.size()), render.title.data());
    for (size_t i = 0; i < rows.size(); ++i) {
        if (fog.visible[i] != 0) {
            std::printf("[v1] search: hit '%s'\n", rows[i].label.data());
        }
    }
    const farlands::ui::search::Result none =
        farlands::ui::search::apply(rows.data(), rows.size(), "zzz");
    std::printf("[v1] search: 'zzz' shows %d rows, no-matches plate %s\n", none.shown,
                none.nothing_matched() ? "on" : "off");

    // The rail, on the same page: its sections, the lit one at two scrolls, and a jump.
    farlands::ui::jumps::Section sections[kMaxRailSections];
    int32_t count = 0;
    if (!farlands::ui::jumps::sections_of(render, sections, kMaxRailSections, count)) {
        std::printf("[v1] rail: the page has more sections than the rail holds\n");
        std::fflush(stdout);
        return 1;
    }
    std::printf("[v1] rail: %d sections, rail %s\n", count,
                farlands::ui::jumps::shown(static_cast<int32_t>(rows.size()), Menu::kVisibleRows)
                    ? "shown"
                    : "hidden");
    for (int32_t i = 0; i < count; ++i) {
        std::printf("[v1] rail: section %d '%s' from row %d, %d rows\n", i,
                    sections[i].title.data(), sections[i].first_row, sections[i].row_count);
    }
    std::printf("[v1] rail: lit at the top %d, lit at row 9 %d, jump to section 1 %.1f px\n",
                farlands::ui::jumps::active(sections, count, 0),
                farlands::ui::jumps::active(sections, count, 9),
                static_cast<double>(farlands::ui::jumps::jump_offset(
                    sections[count > 1 ? 1 : 0], kRowAdvance, kSectionHaloUnits)));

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
