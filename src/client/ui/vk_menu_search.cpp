// The settings page's filter and its rail: the adapter half of briefs 41 and 49.
//
// The rules are engine-free headers (`src/ui/settings_search.hpp`, `settings_jumps.hpp`,
// `settings_categories.hpp`, `shaders_page.hpp`); this file is what a screen needs around them --
// the page's rows read through one place, the filter's cached answer, the rail's entries and the
// jump that moves the body. The headless demo that prints the same answers is a probe now:
// `src/client/probes/vk_brief41_demo.cpp`.
//
// The Shaders page is the one page the static table cannot hold: its rows are the file's strings,
// so they live in the menu and are appended after the last static page. Every reader of a page's
// rows goes through `page_row_at`/`page_row_count`, which is why the page can be appended without
// touching the table.

#include "src/client/ui/vk_menu_search.hpp"

#include "src/client/ui/vk_menu.hpp"
#include "src/client/ui/vk_menu_internal.hpp"

#include "core/json_file.hpp"
#include "ui/settings_categories.hpp"
#include "ui/settings_jumps.hpp"
#include "ui/settings_search.hpp"
#include "ui/shaders_page.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

namespace categories = farlands::ui::categories;
namespace jumps = farlands::ui::jumps;

// The plate's halo above a section, in atlas units: the game's `kUnitSectionShadowBlur`. A jump
// stops this much short of the section so the plate stays whole, and a target inside it is the
// page's top.
constexpr float kSectionHaloUnits = 4.0f;
// The rail's own bound: a page with more sections than this is a page nobody can read anyway.
constexpr int32_t kMaxRailSections = 32;

// The rail's entries for a page: the Settings page's categories, with each one's heading line as
// its first "row", or a table page's own sections. One function for both readers -- the lit
// entry and the jump -- so a scroll and a press cannot disagree about where a section starts.
int32_t rail_entries(int32_t page, const farlands::ui::table::Page* table_page,
                     jumps::Section* out, int32_t capacity) {
    if (out == nullptr || capacity <= 0) return 0;
    if (page == kSettingsPage) {
        if (kSettingsCategoryCount > capacity) return 0;
        for (int32_t i = 0; i < kSettingsCategoryCount; ++i) {
            out[i].title = kSettingsCategories[i].title;
            out[i].first_row = categories::heading_line(kSettingsCategories, kSettingsCategoryCount,
                                                        static_cast<size_t>(i));
            out[i].row_count = categories::rows_of(kSettingsCategories[i]);
        }
        return kSettingsCategoryCount;
    }
    if (table_page == nullptr) return 0;
    int32_t count = 0;
    if (!jumps::sections_of(*table_page, out, capacity, count)) return 0;
    return count;
}

} // namespace

const farlands::ui::Row* Menu::page_row_at(int32_t page, int32_t index) const {
    if (page == kShadersPage && has_shaders_page_) {
        if (shader_open_ >= 0 && shader_open_ < static_cast<int32_t>(shader_detail_pages_.size())) {
            return farlands::ui::table::page_row(
                shader_detail_pages_[static_cast<size_t>(shader_open_)],
                static_cast<size_t>(index));
        }
        return farlands::ui::table::page_row(shaders_page_, static_cast<size_t>(index));
    }
    return menu_row_at(page, index);
}

int32_t Menu::page_row_count(int32_t page) const {
    if (page == kShadersPage && has_shaders_page_) {
        if (shader_open_ >= 0 && shader_open_ < static_cast<int32_t>(shader_detail_pages_.size())) {
            return static_cast<int32_t>(farlands::ui::table::page_row_count(
                shader_detail_pages_[static_cast<size_t>(shader_open_)]));
        }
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
    if (page_ == kShadersPage && has_shaders_page_) {
        if (shader_open_ >= 0 && shader_open_ < static_cast<int32_t>(shader_detail_pages_.size())) {
            return &shader_detail_pages_[static_cast<size_t>(shader_open_)];
        }
        return &shaders_page_;
    }
    const int32_t which = page_ - 1;
    return which >= 0 && which < kMenuPageCount ? &kMenuPages[which] : nullptr;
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
    // Each shader's own page, and where its values start: they follow the list's, so a page's
    // values stay one contiguous run. The title is the shader's name, kept in that page's own
    // strings because the document that named it does not outlive this call.
    shader_detail_rows_.reserve(document.entries.size());
    shader_detail_pages_.reserve(document.entries.size());
    shader_value_first_.reserve(document.entries.size());
    shader_detail_ids_.reserve(document.entries.size());
    int32_t first = static_cast<int32_t>(values_.size());
    for (const farlands::ui::shaders_page::Entry& entry : document.entries) {
        shader_detail_rows_.emplace_back();
        farlands::ui::shaders_page::Page& page = shader_detail_rows_.back();
        farlands::ui::shaders_page::build_detail(entry, page);
        const std::string_view title = page.keep(entry.name);
        shader_detail_pages_.push_back(farlands::ui::shaders_page::page_of(page, title));
        shader_value_first_.push_back(first);
        // The entry's id is what the settings file prefixes a param with (`<id>_<key>`): the
        // page's rows carry the bare key, and this is the only place the id is still in hand.
        shader_detail_ids_.push_back(std::string(entry.id));
        for (const farlands::ui::Row& row : page.rows) {
            values_.push_back(farlands::ui::default_value(row));
            ++first;
        }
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
    if (page_ == kSettingsPage) return kSettingsCategoryCount;
    // The game's Shaders page asks for no jump column: `build_shaders_page` leaves `jumps`
    // false, so the page has no rail buttons, no lit entry and no plate behind them.
    if (page_ == kShadersPage) return 0;
    const farlands::ui::table::Page* page = current_page();
    return page != nullptr ? static_cast<int32_t>(page->section_count) : 0;
}

const char* Menu::section_title(int32_t index) const {
    if (page_ == kSettingsPage) {
        if (index < 0 || index >= kSettingsCategoryCount) return "";
        return kSettingsCategories[index].title.data();
    }
    const farlands::ui::table::Page* page = current_page();
    if (page == nullptr || index < 0 || index >= static_cast<int32_t>(page->section_count)) {
        return "";
    }
    return page->sections[index].title.data();
}

int32_t Menu::active_section() const {
    if (flow_.mode() == ScreenMode::kPause) return -1;
    jumps::Section entries[kMaxRailSections];
    const int32_t count = rail_entries(page_, current_page(), entries, kMaxRailSections);
    if (count <= 0) return -1;
    // The body's top edge as a row: the scroll in pixels over the line's own pitch, plus the
    // plate's halo -- the game's own edge, which is why a jump to a heading lights that heading
    // even though it stops just short of it.
    const float s = panel_scale();
    const float pitch = kRowAdvance * s;
    const float halo = kSectionHaloUnits * s;
    const int32_t first = pitch > 0.0f ? static_cast<int32_t>((clamped_scroll() + halo) / pitch) : 0;
    return jumps::active(entries, count, first);
}

void Menu::jump_to_section(int32_t index) {
    if (flow_.mode() == ScreenMode::kPause) return;
    jumps::Section entries[kMaxRailSections];
    const int32_t count = rail_entries(page_, current_page(), entries, kMaxRailSections);
    if (index < 0 || index >= count) return;
    const float s = panel_scale();
    const float pitch = kRowAdvance * s;
    const float halo = kSectionHaloUnits * s;
    scroll_ = jumps::jump_offset(entries[index], pitch, halo);
    // The selection follows the jump: the entry's first row, so Enter names something the
    // player can see. On the Settings page that is the category's first row, not its heading.
    selected_ = page_ == kSettingsPage
                    ? categories::first_row(kSettingsCategories, kSettingsCategoryCount,
                                            static_cast<size_t>(index))
                    : std::max(0, entries[index].first_row);
    hover_row_ = -1;
}

} // namespace detail
} // namespace vk1
