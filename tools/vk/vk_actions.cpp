// The action map's two window-and-disk halves. See vk_actions.hpp for the rule; everything
// that can be tested without a window or a file lives in the header.

#include "tools/vk/vk_actions.hpp"

#include "core/platform.hpp"
#include "tools/vk/vk_window.hpp"

#include <cstdio>
#include <string>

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
    if (!farlands::active_platform().read_text(kFilePath, text)) {
        // A first run has no file, and that is the defaults, not an error.
        return false;
    }
    const int32_t rejected = load_text(text);
    if (rejected > 0) {
        std::printf("[v1] bind: %d line(s) of %s did not apply; those actions keep their "
                    "defaults\n",
                    rejected, kFilePath);
        std::fflush(stdout);
    }
    return true;
}

bool ActionMap::save_file() const {
    const std::string text = to_text();
    if (!farlands::active_platform().atomic_write_text(kFilePath, text)) {
        std::printf("[v1] bind: could not write %s\n", kFilePath);
        std::fflush(stdout);
        return false;
    }
    return true;
}

} // namespace vk1
