// The settings file's one write and its once-a-frame check. See vk_launcher.hpp.
//
// Split out of `vk_launcher.cpp` at the 500-line cap, with the two functions moved here as they
// were: the run's four keys, the table's rows and the Shaders page's block are one atomic write,
// and the check decides whether this frame made one.

#include "src/client/ui/vk_launcher.hpp"

#include "src/client/player/vk_look.hpp"
#include "src/client/makers/vk_maker_rows.hpp"
#include "src/client/ui/vk_menu.hpp"
#include "src/client/ui/vk_menu_shaders.hpp"
#include "src/client/platform/vk_options.hpp"

#include "core/platform.hpp"
#include "ui/v1_settings_file.hpp"

#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

void load_settings_for_run(farlands::ui::launcher::V1Settings& values) {
    const farlands::ui::launcher::SettingsLoad loaded = farlands::ui::launcher::load_v1_settings(
        farlands::active_platform(), farlands::ui::launcher::kV1SettingsPath, values);
    values = loaded.values;
    for (const std::string& message : loaded.messages) {
        // One line each, and the default stands: a file a future build wrote is worth a
        // note, not a failed launch.
        std::printf("[v1] settings: %s\n", message.c_str());
    }
    std::printf("[v1] settings: %d of V1's own rows read from %s\n", loaded.known,
                farlands::ui::launcher::kV1SettingsPath);
    std::fflush(stdout);
}

void RunLauncher::begin(const Options& options, Launcher& launcher) {
    // The run's own flags are the defaults, so `--noise` still means what it
    // meant; the file is what a previous session chose. `--nocull` is not one of them: it is a
    // diagnostic override for this run, applied by the frame loop (`vk_scene.cpp`), and
    // writing it into the file would leave the next session with culling off and no trace of
    // why it got that way.
    settings.look_sensitivity = kDefaultLookSensitivity;
    settings.frustum_culling = true;
    settings.noisy_blocks = options.noise;
    load_settings_for_run(settings);
    table = farlands::ui::table_file::load_file(
                farlands::active_platform(), farlands::ui::launcher::kV1SettingsPath,
                farlands::ui::table_file::default_store())
                .store;
    title_up = options.launcher;
    start_requested = options.launcher_start;
    start_frames = options.launcher_start_frames;
    if (title_up) launcher.open(read_world());
}

bool RunLauncher::frame(Launcher& launcher, Window& window, Menu& menu) {
    if (!title_up) return false;
    // `--launcher-start`: the same press the primary row takes from Enter, once, so a run
    // can enter the world with no keyboard at all. It waits for the world behind the title,
    // which is when a person presses CONTINUE: the title has been drawn by then.
    ++frames_up;
    const bool waited = start_frames > 0 ? frames_up >= start_frames : launcher.world_ready();
    if (start_requested && !start_sent && waited) {
        start_sent = true;
        farlands::ui::Input press;
        press.activate = true;
        launcher.update(press, false);
    }
    title_up = launcher_step(launcher, window, menu);
    return title_up;
}

void RunLauncher::save_if_dirty(const Menu& menu) {
    // A maker's row (its dark mode, its noise) is a change the menu never sees, so the run's own
    // flag is what this frame's write is decided by as well.
    if (take_maker_row_change()) settings_dirty = true;
    save_settings_if_changed(settings, table, settings_dirty, menu);
}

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
    std::printf("[v1] settings: saved look %.4f, culling %d, noise %.0f, hiz %d, "
                "%d stored rows\n",
                static_cast<double>(values.look_sensitivity), values.frustum_culling ? 1 : 0,
                static_cast<double>(values.noisy_blocks), values.hiz_occlusion ? 1 : 0, rows);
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
