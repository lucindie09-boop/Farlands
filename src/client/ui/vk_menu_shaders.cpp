// The Shaders page's rows in V1's settings file. See vk_menu_shaders.hpp.
//
// The page is `vk_menu_search.cpp`'s: `data/shaders.json` read into rows, the switches on one page
// and each shader's params on a page of their own. A row's value lives in the menu's flat value
// list, so this file is two walks -- save over that list, restore into it -- and no second reader.
// The names are the game's: a switch is its row key (`shader_crt_on`, `world_bend_on`), a param is
// `<shader id>_<key>` (`anime_anime_flatten`), which is what `settings_menu_save.cpp` writes.

#include "src/client/ui/vk_menu_shaders.hpp"

#include "src/client/ui/vk_menu.hpp"
#include "src/client/ui/vk_menu_internal.hpp"

#include "ui/settings_schema.hpp"
#include "ui/shaders_page.hpp"
#include "ui/v1_settings_table.hpp"

#include <cmath>
#include <cstdio>
#include <limits>
#include <cstdlib>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

namespace page = farlands::ui::shaders_page;
namespace table_file = farlands::ui::table_file;

// One row's value as the file's text: the row's own formatter, fed the number the menu holds.
std::string row_text(const farlands::ui::Row& row, double number) {
    farlands::ui::Value value = farlands::ui::Value::of_number(number);
    value.flag = number != 0.0;
    value.choice = static_cast<int32_t>(number + (number < 0.0 ? -0.5 : 0.5));
    return table_file::format_value(row, value);
}

}  // namespace

std::string Menu::shader_cfg_block() const {
    std::vector<page::CfgRow> rows;
    // The switches: the Shaders page's own rows, in the page's order.
    const int32_t switches = page_row_count(kShadersPage);
    for (int32_t i = 0; i < switches; ++i) {
        const farlands::ui::Row* row = page_row_at(kShadersPage, i);
        if (row == nullptr) continue;
        const std::string key(row->key);
        const double number = value_of(key.c_str());
        if (std::isnan(number)) continue;
        rows.push_back(page::CfgRow{key, row_text(*row, number)});
    }
    // Then each shader's params, `<id>_<key>`: the same value run the page draws.
    for (size_t d = 0; d < shader_detail_rows_.size() && d < shader_detail_ids_.size(); ++d) {
        const page::Page& detail = shader_detail_rows_[d];
        const size_t first = static_cast<size_t>(shader_value_first_[d]);
        for (size_t i = 0; i < detail.rows.size(); ++i) {
            const farlands::ui::Row& row = detail.rows[i];
            if (first + i >= values_.size()) break;
            const double number = number_of(row, values_[first + i]);
            rows.push_back(page::CfgRow{shader_detail_ids_[d] + "_" + std::string(row.key),
                                        row_text(row, number)});
        }
    }
    return page::format_cfg(rows);
}

bool Menu::is_shader_row(const char* key) const {
    if (key == nullptr) return false;
    const int32_t switches = page_row_count(kShadersPage);
    for (int32_t i = 0; i < switches; ++i) {
        const farlands::ui::Row* row = page_row_at(kShadersPage, i);
        if (row != nullptr && row->key == key) return true;
    }
    for (const page::Page& detail : shader_detail_rows_) {
        for (const farlands::ui::Row& row : detail.rows) {
            if (row.key == key) return true;
        }
    }
    return false;
}

double Menu::shader_param_value(const char* key) const {
    if (key == nullptr) return std::numeric_limits<double>::quiet_NaN();
    for (size_t d = 0; d < shader_detail_rows_.size() && d < shader_value_first_.size(); ++d) {
        const page::Page& detail = shader_detail_rows_[d];
        for (size_t i = 0; i < detail.rows.size(); ++i) {
            if (detail.rows[i].key != key) continue;
            const size_t at = static_cast<size_t>(shader_value_first_[d]) + i;
            if (at >= values_.size()) return std::numeric_limits<double>::quiet_NaN();
            return number_of(detail.rows[i], values_[at]);
        }
    }
    return std::numeric_limits<double>::quiet_NaN();
}

int32_t Menu::restore_shader_cfg(std::string_view text) {
    std::vector<page::CfgRow> rows;
    page::parse_cfg(text, rows);
    int32_t set = 0;
    int32_t unknown = 0;
    for (const page::CfgRow& row : rows) {
        // The file's own name back to the menu's row: a switch by its key, a param by
        // `<id>_<key>` and the shader's id in the same order the pages were built.
        const farlands::ui::Row* found = nullptr;
        size_t index = 0;
        const int32_t switches = page_row_count(kShadersPage);
        const int32_t switch_base = switches > 0 ? page_first_value_of(kShadersPage) : 0;
        for (int32_t i = 0; i < switches && found == nullptr; ++i) {
            const farlands::ui::Row* candidate = page_row_at(kShadersPage, i);
            if (candidate != nullptr && candidate->key == row.key) {
                found = candidate;
                index = static_cast<size_t>(switch_base) + static_cast<size_t>(i);
            }
        }
        for (size_t d = 0; d < shader_detail_rows_.size() && found == nullptr; ++d) {
            const page::Page& detail = shader_detail_rows_[d];
            const std::string prefix = shader_detail_ids_[d] + "_";
            for (size_t i = 0; i < detail.rows.size() && found == nullptr; ++i) {
                if (prefix + std::string(detail.rows[i].key) == row.key) {
                    found = &detail.rows[i];
                    index = static_cast<size_t>(shader_value_first_[d]) + i;
                }
            }
        }
        if (found == nullptr) {
            ++unknown;
            continue;
        }
        const char* begin = row.text.c_str();
        char* end = nullptr;
        const double number = std::strtod(begin, &end);
        if (end == begin || index >= values_.size()) continue;
        farlands::ui::Value value;
        value.number = number;
        value.flag = number != 0.0;
        values_[index] = farlands::ui::clamp_to_row(*found, value);
        ++set;
    }
    std::printf("[v1] settings: %d shader rows restored, %d unknown\n", static_cast<int>(set),
                static_cast<int>(unknown));
    std::fflush(stdout);
    return set;
}

std::string shader_cfg_block(const Menu& menu) { return menu.shader_cfg_block(); }

int32_t restore_shader_cfg(std::string_view text, Menu& menu) {
    return menu.restore_shader_cfg(text);
}

}  // namespace detail
}  // namespace vk1
