// `--settings-demo`: set three rows, save them to V1's own settings file, read the file back,
// and print what a person would get. See vk_menu_apply.hpp.
//
// Headless on purpose: the file's round trip and the apply table are the two things a machine
// without a window can check, and the prediction below is the one a person can work out from
// the table -- three rows moved, and every one of them has a hook now that the General, Gui and
// Lighting pages are wired (the render distance, the HUD's scale and the cloud layer count).

#include "tools/vk/vk_menu_apply.hpp"

#include "tools/vk/vk_apply.hpp"
#include "tools/vk/vk_platform.hpp"
#include "ui/v1_settings_table.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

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

} // namespace

void run_settings_demo() {
    // A user directory of this demo's own, so the run cannot read or write the real one.
    VkPlatform& platform = install("user_settings_demo");
    const std::string path = "user://v1_settings_demo.cfg";

    Store store = farlands::ui::table_file::default_store();
    for (const Wanted& wanted : kWanted) store.set(wanted.path, wanted.text);

    std::string error;
    const bool saved = farlands::ui::table_file::save_file(platform, path, store, &error);
    std::printf("[v1] settings-demo: wrote %s, %s\n", platform.resolve(path).c_str(),
                saved ? "ok" : error.c_str());

    const auto loaded = farlands::ui::table_file::load_file(
        platform, path, farlands::ui::table_file::default_store());
    std::printf("[v1] settings-demo: read back %d rows, %d message(s)\n", loaded.set_rows,
                static_cast<int>(loaded.messages.size()));
    for (const std::string& message : loaded.messages) {
        std::printf("[v1] settings-demo:   %s\n", message.c_str());
    }

    // What the run would honour, row by row, from the same table the screen reads.
    int32_t moved = 0;
    int32_t applied = 0;
    for (const Wanted& wanted : kWanted) {
        const farlands::ui::table_file::Entry* entry = loaded.store.find(wanted.path);
        const bool kept = entry != nullptr && entry->text == wanted.text;
        ++moved;
        // The row's key, without the section, is what the apply table is keyed by.
        const std::string key = std::string(wanted.path).substr(std::string(wanted.path).find('/') + 1);
        const ApplyHook* hook = find_hook(key);
        if (hook != nullptr) ++applied;
        std::printf("[v1] settings-demo: %s=%s %s, %s\n", wanted.path,
                    entry != nullptr ? entry->text.c_str() : "(missing)",
                    kept ? "kept" : "changed", hook != nullptr ? "applied in V1" : "not applied in V1");
    }
    // The hand-worked prediction: three rows moved, and each of the three pages has a hook for
    // its row (distance in General, scale in General, cloud_layers in Lighting).
    std::printf("[v1] settings-demo: prediction 3 rows, 3 applied, 0 not applied\n");
    const bool matches = moved == 3 && applied == 3;
    std::printf("[v1] settings-demo: measured   %d rows, %d applied, %d not applied -- %s\n",
                moved, applied, moved - applied, matches ? "matches" : "DOES NOT MATCH");

    // Every row with no hook, once: the same report the screen prints when it first opens.
    print_not_applied(loaded.store);
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
