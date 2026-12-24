// The menu's value setters: the three ways a value arrives from outside the screen -- a number
// from the driver (`set_number`, used by `--chunks` and the probes), a colour from a saved file,
// and the text form `--set` and `v1_settings.cfg` share.
//
// Split from `vk_menu.cpp` at the line cap. These three all do the same walk -- every page,
// every row, match the key -- so they are one file with one idea: a key names a row wherever
// it is, and the row's own arithmetic does the clamping.

#include "src/client/ui/vk_menu.hpp"

#include "src/client/ui/vk_menu_internal.hpp"

#include "ui/v1_settings_table.hpp"

#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

void Menu::seed_from_store(const farlands::ui::table_file::Store& store) {
    size_t seeded = 0;
    // The row is found by its key across every page, through the same private accessors the
    // setters use: a free helper cannot see them, and a key is unique across the table's rows.
    farlands::ui::table_file::for_each_row(
        [this, &store, &seeded](const farlands::ui::Row& row, const std::string& path) {
            const farlands::ui::table_file::Entry* entry = store.find(path);
            if (entry == nullptr || !entry->stored) return;
            farlands::ui::Value value;
            if (!farlands::ui::table_file::parse_value(row, entry->text, value)) return;
            for (int32_t page = 0; page < page_count(); ++page) {
                const int32_t rows = page_row_count(page);
                for (int32_t i = 0; i < rows; ++i) {
                    const farlands::ui::Row* here = page_row_at(page, i);
                    if (here == nullptr || here->key != row.key) continue;
                    const auto at = static_cast<size_t>(page_first_value_of(page)) + static_cast<size_t>(i);
                    if (at >= values_.size()) return;
                    values_[at] = farlands::ui::clamp_to_row(row, value);
                    ++seeded;
                    return;
                }
            }
        });
    std::printf("[v1] settings: %zu saved rows shown on the screen\n", seeded);
    std::fflush(stdout);
}

void Menu::set_number(const char* key, double value, bool record) {
    // Every page, not only the one on screen: a key names a row wherever it is, which is
    // what `--set` and the run's own `--chunks` need.
    for (int32_t page = 0; page < page_count(); ++page) {
        const int32_t rows = page_row_count(page);
        for (int32_t i = 0; i < rows; ++i) {
            const farlands::ui::Row* row = page_row_at(page, i);
            if (row->key != key) {
                continue;
            }
            // The row's own arithmetic, so a value the caller passes is snapped and bounded
            // exactly as the page would have clamped it.
            farlands::ui::Value set;
            set.number = value;
            set.flag = value != 0.0;
            const auto index = static_cast<size_t>(page_first_value_of(page)) + static_cast<size_t>(i);
            values_[index] = farlands::ui::clamp_to_row(*row, set);
            // A display-only set stops here: the value is the screen's, and nothing applies it
            // back over the run's own state.
            if (record) {
                pending_.push_back(
                    Change{std::string(row->key), number_of(*row, values_[index])});
            }
            return;
        }
    }
    // A shader's own param is not on a page the loop above walks -- it lives on that shader's
    // detail page, drawn only while the page is open -- so the same key is looked for there. The
    // value is the param's own, and it is saved in the stack's block like any other.
    for (size_t d = 0; d < shader_detail_rows_.size(); ++d) {
        const farlands::ui::shaders_page::Page& detail = shader_detail_rows_[d];
        const size_t first = static_cast<size_t>(shader_value_first_[d]);
        for (size_t i = 0; i < detail.rows.size(); ++i) {
            const farlands::ui::Row& row = detail.rows[i];
            if (row.key != key || first + i >= values_.size()) continue;
            farlands::ui::Value set;
            set.number = value;
            set.flag = value != 0.0;
            values_[first + i] = farlands::ui::clamp_to_row(row, set);
            Change change{std::string(row.key), number_of(row, values_[first + i])};
            change.shader = true;
            pending_.push_back(change);
            return;
        }
    }
    // A key the table does not hold is a caller's mistake, and saying so is cheaper than a
    // run that quietly ignored half its arguments.
    std::printf("[v1] settings: no row '%s'\n", key != nullptr ? key : "(null)");
}

void Menu::set_colour(const char* key, const farlands::Color& colour) {
    for (int32_t page = 0; page < page_count(); ++page) {
        const int32_t rows = page_row_count(page);
        for (int32_t i = 0; i < rows; ++i) {
            const farlands::ui::Row* row = page_row_at(page, i);
            if (row->key != key) {
                continue;
            }
            if (row->kind != farlands::ui::RowKind::kColour) {
                std::printf("[v1] settings: '%s' is not a colour row\n", key);
                return;
            }
            const auto index = static_cast<size_t>(page_first_value_of(page)) + static_cast<size_t>(i);
            farlands::ui::Value set;
            set.colour = colour;
            values_[index] = farlands::ui::clamp_to_row(*row, set);
            Change change{std::string(row->key), number_of(*row, values_[index])};
            change.colour = values_[index].colour;
            change.has_colour = true;
            pending_.push_back(change);
            return;
        }
    }
    std::printf("[v1] settings: no row '%s'\n", key != nullptr ? key : "(null)");
}

void Menu::set_value_from_text(const char* key, const std::string& text) {
    for (int32_t page = 0; page < page_count(); ++page) {
        const int32_t rows = page_row_count(page);
        for (int32_t i = 0; i < rows; ++i) {
            const farlands::ui::Row* row = page_row_at(page, i);
            if (row->key != key) {
                continue;
            }
            farlands::ui::Value set;
            // The same reader `v1_settings.cfg` uses, so `--set` and a saved file accept
            // exactly the same text: a colour as r,g,b,a and a number or a toggle as one.
            if (!farlands::ui::table_file::parse_value(*row, text, set)) {
                std::printf("[v1] settings: cannot read '%s' for '%s'\n", text.c_str(), key);
                return;
            }
            const auto index = static_cast<size_t>(page_first_value_of(page)) + static_cast<size_t>(i);
            values_[index] = farlands::ui::clamp_to_row(*row, set);
            Change change{std::string(row->key), number_of(*row, values_[index])};
            if (row->kind == farlands::ui::RowKind::kColour) {
                change.colour = values_[index].colour;
                change.has_colour = true;
            }
            pending_.push_back(change);
            return;
        }
    }
    // A shader's own param lives on that shader's detail page, which the loop above does not walk
    // (it draws only while the page is open), so the same key is read there: `--set
    // anime_flatten=0.5` names a row the same way a switch does.
    for (size_t d = 0; d < shader_detail_rows_.size(); ++d) {
        const farlands::ui::shaders_page::Page& detail = shader_detail_rows_[d];
        const size_t first = static_cast<size_t>(shader_value_first_[d]);
        for (size_t i = 0; i < detail.rows.size(); ++i) {
            const farlands::ui::Row& row = detail.rows[i];
            if (row.key != key || first + i >= values_.size()) continue;
            farlands::ui::Value set;
            if (!farlands::ui::table_file::parse_value(row, text, set)) {
                std::printf("[v1] settings: cannot read '%s' for '%s'\n", text.c_str(), key);
                return;
            }
            values_[first + i] = farlands::ui::clamp_to_row(row, set);
            Change change{std::string(row.key), number_of(row, values_[first + i])};
            change.shader = true;
            if (row.kind == farlands::ui::RowKind::kColour) {
                change.colour = values_[first + i].colour;
                change.has_colour = true;
            }
            pending_.push_back(change);
            return;
        }
    }
    std::printf("[v1] settings: no row '%s'\n", key != nullptr ? key : "(null)");
}

} // namespace detail
} // namespace vk1
