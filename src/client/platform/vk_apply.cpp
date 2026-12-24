// The apply-hook table's one lookup and its report. See vk_apply.hpp.

#include "src/client/platform/vk_apply.hpp"

#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {
namespace {

using PageTable = const ApplyHook* (*)(size_t&);

// Every page's file, in the table's page order. A page with no hook is still here: its
// absence is a statement, not an omission.
const PageTable kPageTables[] = {general_hooks, sky_hooks, lighting_hooks, render_hooks,
                                 advanced_hooks, gui_hooks, maker_hooks};

} // namespace

const ApplyHook* find_hook(std::string_view key) {
    for (const PageTable page : kPageTables) {
        size_t count = 0;
        const ApplyHook* hooks = page(count);
        for (size_t i = 0; i < count; ++i) {
            if (hooks[i].key == key) return &hooks[i];
        }
    }
    return nullptr;
}

bool is_table_row(std::string_view key) {
    bool found = false;
    farlands::ui::table_file::for_each_row(
        [&key, &found](const farlands::ui::Row& row, const std::string&) {
            if (row.key == key) found = true;
        });
    return found;
}

size_t hooked_row_count() {
    size_t total = 0;
    for (const PageTable page : kPageTables) {
        size_t count = 0;
        page(count);
        total += count;
    }
    return total;
}

void print_not_applied(const farlands::ui::table_file::Store& store) {
    size_t rows = 0;
    size_t missing = 0;
    farlands::ui::table_file::for_each_row(
        [&store, &rows, &missing](const farlands::ui::Row& row, const std::string& path) {
            if (store.find(path) == nullptr) return;
            ++rows;
            if (find_hook(row.key) != nullptr) return;
            ++missing;
            std::printf("[v1] settings: %s (%s) is not applied in V1\n", std::string(row.key).c_str(),
                        path.c_str());
        });
    std::printf("[v1] settings: %d of %d stored rows have a hook in V1\n",
                static_cast<int>(rows - missing), static_cast<int>(rows));
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
