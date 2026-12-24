// The action map's two window-and-disk halves. See vk_actions.hpp for the rule; everything
// that can be tested without a window or a file lives in the header.
//
// The file is the game's `user://settings.cfg`: its `[controls]` section holds one line an action
// in the game's own event text (`vk_actions_cfg.hpp`), so a key the player sets in the game is the
// key V1 starts with and a key V1 sets is the key the game reads back.

#include "src/client/player/vk_actions.hpp"

#include "src/client/player/vk_actions_cfg.hpp"

#include "core/platform.hpp"
#include "src/client/platform/vk_window.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {

void ActionMap::poll(const Window& window) {
    for (int32_t i = 0; i < kActionCount; ++i) {
        const auto index = static_cast<size_t>(i);
        const Binding bound = bindings_[index];
        // A virtual key is a key the window is not reporting, held by a script: it goes through
        // the same binding, so a rebinding is what decides whether it fires.
        const bool virtual_key =
            !bound.mouse && virtual_keys_[static_cast<size_t>(bound.key)];
        const bool now =
            bound.mouse ? window.mouse_down(bound.button)
                        : (window.key_down(bound.key) || virtual_key);
        pressed_[index] = now && !down_[index];
        down_[index] = now;
    }
}

bool ActionMap::load_file() {
    std::string text;
    // The game's file first: its `[controls]` section is the one place a binding lives now.
    if (farlands::active_platform().read_text(kFilePath, text)) {
        int32_t skipped = 0;
        const std::vector<std::string> lines = controls_cfg::binding_lines(text, &skipped);
        if (!lines.empty()) {
            // The same conflict rule a `--bind` takes: a file is not a second opinion.
            const int32_t rejected = apply_all(lines) + skipped;
            if (rejected > 0) {
                std::printf("[v1] bind: %d line(s) of %s did not apply; those actions keep their "
                            "defaults\n",
                            rejected, kFilePath);
                std::fflush(stdout);
            }
            return true;
        }
    }
    // Nothing to read there, so the file V1 wrote before this one is read once and imported: its
    // lines are V1's own `action=Name` text, which is the form `load_text` already takes.
    if (!farlands::active_platform().read_text(kLegacyFilePath, text)) {
        // A first run has no file of either kind, and that is the defaults, not an error.
        return false;
    }
    const int32_t rejected = load_text(text);
    if (rejected > 0) {
        std::printf("[v1] bind: %d line(s) of %s did not apply; those actions keep their "
                    "defaults\n",
                    rejected, kLegacyFilePath);
        std::fflush(stdout);
    }
    std::printf("[v1] bind: %s imported into %s\n", kLegacyFilePath, kFilePath);
    std::fflush(stdout);
    (void)save_file();
    return true;
}

bool ActionMap::save_file() const {
    // The settings file is the game's, so its other lines are kept as they are and only the
    // `[controls]` section is replaced: writing a rebind must not cost a setting.
    std::string text;
    const bool has_file = farlands::active_platform().read_text(kFilePath, text);
    std::string out = controls_cfg::without_section(
        has_file ? std::string_view(text) : std::string_view());
    const std::string section = controls_cfg::section_text(*this);
    // A file that was empty (a first run) starts on the section, not on its blank spacer line.
    out += out.empty() ? section.substr(1) : section;
    if (!farlands::active_platform().atomic_write_text(kFilePath, out)) {
        std::printf("[v1] bind: could not write %s\n", kFilePath);
        std::fflush(stdout);
        return false;
    }
    return true;
}

} // namespace vk1
