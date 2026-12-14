// The settings file's one write and its once-a-frame check. See vk_launcher.hpp.
//
// Split out of `vk_launcher.cpp` at the 500-line cap, with the two functions moved here as they
// were: the run's four keys, the table's rows and the Shaders page's block are one atomic write,
// and the check decides whether this frame made one.

#include "tools/vk/vk_launcher.hpp"

#include "tools/vk/vk_maker_rows.hpp"
#include "tools/vk/vk_menu.hpp"
#include "tools/vk/vk_menu_shaders.hpp"

#include "core/platform.hpp"
#include "ui/v1_settings_file.hpp"

#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

bool save_settings_for_run(const farlands::ui::launcher::V1Settings& values,
                           farlands::ui::table_file::Store& table, const Menu& menu) {
    // One file, one write: V1's four keys, the table's rows, then the Shaders page's block. The
    // makers' two rows are read off their screens into the store first, so the write sees them.
    collect_maker_rows(table);
    std::string text = farlands::ui::launcher::format_v1_settings(values);
    text += farlands::ui::table_file::format_body(table);
    text += shader_cfg_block(menu);
    if (!farlands::active_platform().atomic_write_text(farlands::ui::launcher::kV1SettingsPath,
                                                       text)) {
        std::printf("[v1] settings: could not write %s\n", farlands::ui::launcher::kV1SettingsPath);
        std::fflush(stdout);
        return false;
    }
    int32_t rows = 0;
    for (const farlands::ui::table_file::Entry& entry : table.entries) {
        if (entry.stored) ++rows;
    }
    std::printf("[v1] settings: saved look %.4f, culling %d, noise %.0f, far field %d, "
                "%d stored rows\n",
                static_cast<double>(values.look_sensitivity), values.frustum_culling ? 1 : 0,
                static_cast<double>(values.noisy_blocks), values.far_field ? 1 : 0, rows);
    std::fflush(stdout);
    return true;
}

void save_settings_if_changed(const farlands::ui::launcher::V1Settings& values,
                              farlands::ui::table_file::Store& table, bool& dirty,
                              const Menu& menu) {
    if (!dirty) return;
    dirty = false;    (void)save_settings_for_run(values, table, menu);
}

}  // namespace detail
}  // namespace vk1
