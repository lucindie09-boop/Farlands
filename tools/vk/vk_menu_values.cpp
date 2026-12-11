// The menu's value setters: the three ways a value arrives from outside the screen -- a number
// from the driver (`set_number`, used by `--chunks` and the probes), a colour from a saved file,
// and the text form `--set` and `v1_settings.cfg` share.
//
// Split from `vk_menu.cpp` at the line cap. These three all do the same walk -- every page,
// every row, match the key -- so they are one file with one idea: a key names a row wherever
// it is, and the row's own arithmetic does the clamping.

#include "tools/vk/vk_menu.hpp"

#include "tools/vk/vk_menu_internal.hpp"

#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

void Menu::set_number(const char* key, double value) {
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
            const auto index = static_cast<size_t>(page_first_value_of(page) + i);
            values_[index] = farlands::ui::clamp_to_row(*row, set);
            pending_.push_back(Change{std::string(row->key), number_of(*row, values_[index])});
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
            const auto index = static_cast<size_t>(page_first_value_of(page) + i);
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
            const auto index = static_cast<size_t>(page_first_value_of(page) + i);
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
    std::printf("[v1] settings: no row '%s'\n", key != nullptr ? key : "(null)");
}

} // namespace detail
} // namespace vk1
