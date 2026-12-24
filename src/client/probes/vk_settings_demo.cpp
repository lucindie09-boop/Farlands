// `--settings-demo`: set three rows, save them, read them back, and print what a person
// would get. Two files are exercised now that V1 writes the game's `settings.cfg` (D6):
// the new file's round trip, and the one-time import from the old `v1_settings.cfg`.
//
// Headless on purpose: the file's round trip and the apply table are the two things a
// machine without a window can check, and the prediction below is the one a person can
// work out from the table -- three rows moved, and every one of them has a hook now that
// the General, Gui and Lighting pages are wired.

#include "src/client/ui/vk_menu_apply.hpp"

#include "src/client/platform/vk_apply.hpp"
#include "src/client/platform/vk_platform.hpp"
#include "ui/settings_cfg.hpp"
#include "ui/v1_settings_table.hpp"

#include <cstdio>
#include <cstring>
#include <string>

namespace vk1 {
namespace detail {
namespace {

using farlands::ui::table_file::Store;

// The keys a person would move in a minute, and the text the menu would write for them.
struct Wanted {
    const char* path;
    const char* text;
};

constexpr Wanted kWanted[] = {
    {"render/distance", "16"},
    {"gui/scale", "3"},
    {"lighting/cloud_layers", "1"},
};

// The three rows, written into the old file's `section/key=value` form for the import step.
std::string legacy_text(const Store& store) {
    std::string text = "# Farlands V1 settings, game rows.\n";
    for (const Wanted& wanted : kWanted) {
        const auto* entry = store.find(wanted.path);
        if (entry == nullptr) continue;
        text += wanted.path;
        text += '=';
        text += entry->text;
        text += '\n';
    }
    return text;
}

void report_rows(const Store& store) {
    int32_t moved = 0;
    int32_t applied = 0;
    for (const Wanted& wanted : kWanted) {
        const auto* entry = store.find(wanted.path);
        const bool kept = entry != nullptr && entry->text == wanted.text;
        ++moved;
        // The row's key, without the section, is what the apply table is keyed by.
        const std::string path(wanted.path);
        const std::string key = path.substr(path.find('/') + 1);
        const ApplyHook* hook = find_hook(key);
        if (hook != nullptr) ++applied;
        std::printf("[v1] settings-demo: %s=%s %s, %s\n", wanted.path,
                    entry != nullptr ? entry->text.c_str() : "(missing)",
                    kept ? "kept" : "changed",
                    hook != nullptr ? "applied in V1" : "not applied in V1");
    }
    std::printf("[v1] settings-demo: prediction 3 rows, 3 applied, 0 not applied\n");
    const bool matches = moved == 3 && applied == 3;
    std::printf("[v1] settings-demo: measured   %d rows, %d applied, %d not applied -- %s\n", moved,
                applied, moved - applied, matches ? "matches" : "DOES NOT MATCH");
    print_not_applied(store);
}

} // namespace

void run_settings_demo() {
    // A user directory of this demo's own, so the run cannot read or write the real one.
    VkPlatform& platform = install("user_settings_demo");
    const Store defaults = farlands::ui::table_file::default_store();
    Store store = defaults;
    for (const Wanted& wanted : kWanted) store.set(wanted.path, wanted.text);

    // 1. The game's file: write it, read it back through the same reader a launch uses.
    (void)platform.remove_file(farlands::ui::cfg_file::kSettingsCfgPath);
    std::string error;
    const bool saved = farlands::ui::cfg_file::save(platform, store, &error);
    std::printf("[v1] settings-demo: wrote %s, %s\n",
                platform.resolve(farlands::ui::cfg_file::kSettingsCfgPath).c_str(),
                saved ? "ok" : error.c_str());
    const auto opened = farlands::ui::cfg_file::open(platform, defaults);
    std::printf("[v1] settings-demo: settings.cfg read back %d rows, %d message(s), %s\n",
                opened.load.set_rows, static_cast<int>(opened.load.messages.size()),
                opened.imported ? "imported" : "not imported");
    for (const std::string& message : opened.load.messages) {
        std::printf("[v1] settings-demo:   %s\n", message.c_str());
    }

    // 2. The old file, when the new one is absent: the rows are imported once and the new
    // file is written, which is what an upgrade from V1's own settings does.
    (void)platform.remove_file(farlands::ui::cfg_file::kSettingsCfgPath);
    const bool legacy_wrote =
        platform.atomic_write_text(farlands::ui::cfg_file::kLegacyPath, legacy_text(store));
    const auto imported = farlands::ui::cfg_file::open(platform, defaults);
    std::printf("[v1] settings-demo: v1_settings.cfg written %s, imported %d rows, %d message(s)\n",
                legacy_wrote ? "ok" : "failed", imported.load.set_rows,
                static_cast<int>(imported.load.messages.size()));
    const auto second = farlands::ui::cfg_file::open(platform, defaults);
    std::printf("[v1] settings-demo: second open %s (the import happens once)\n",
                second.imported ? "IMPORTED AGAIN" : "read settings.cfg");

    report_rows(imported.load.store);
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
