// The makers' stored rows: the change flag and the write. See vk_maker_rows.hpp.

#include "src/client/makers/vk_maker_rows.hpp"

#include "src/client/makers/vk_block_maker.hpp"
#include "src/client/makers/vk_skin_maker.hpp"

#include <cstddef>

namespace vk1 {
namespace detail {

namespace {

namespace table_file = farlands::ui::table_file;

// True once a maker moved a stored row; the run's save clears it.
bool g_changed = false;

// One row written from the live screen's value, through the row's own formatter and clamp, so
// the file carries the same text the menu would write for a row of its own pages.
void write_row(table_file::Store& store, const char* key, farlands::ui::Value value) {
    table_file::for_each_row([&store, &key, &value](const farlands::ui::Row& row,
                                                    const std::string& path) {
        if (row.key != key) return;
        store.set(path, table_file::format_value(row, farlands::ui::clamp_to_row(row, value)));
    });
}

}  // namespace

void maker_row_changed() { g_changed = true; }

bool take_maker_row_change() {
    const bool changed = g_changed;
    g_changed = false;
    return changed;
}

void collect_maker_rows(table_file::Store& store) {
    const bool dark = skin_maker().dark();
    write_row(store, "skin_dark_mode", farlands::ui::Value::of_flag(dark));
    write_row(store, "block_noise", farlands::ui::Value::of_number(block_maker().noise()));
}

}  // namespace detail
}  // namespace vk1
