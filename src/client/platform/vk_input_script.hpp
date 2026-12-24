#ifndef FARLANDS_VK_INPUT_SCRIPT_HPP
#define FARLANDS_VK_INPUT_SCRIPT_HPP

// -----------------------------------------------------------------------------
// Scripted input: timed keys, mouse buttons and pointer moves injected through
// `Window`, so the frame loop sees them through the same reads as a real device.
//
// `--input <seconds>,<Name>[,<hold>]` presses a key or mouse button (names are
// `vk_keys.hpp`'s: `W`, `Space`, `Mouse:Left`) for `hold` seconds (default 0.1)
// starting at `seconds` after the first frame. `--pointer <seconds>,<x>,<y>`
// moves the pointer at that time. Both flags repeat; the run prints each edge.
//
// The parsing is inline and engine-free so the unit tests can pin the syntax
// without a window, a GPU or Vulkan.
// -----------------------------------------------------------------------------

#include "src/client/platform/vk_keys.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace vk1 {
class Window;
namespace detail {

struct InputEvent {
    double at = 0.0;
    double hold = 0.1;
    bool mouse = false;
    bool pointer = false;
    Key key = Key::kUnknown;
    MouseButton button = MouseButton::kLeft;
    double x = 0.0;
    double y = 0.0;
};

inline std::string_view input_trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

inline bool input_number(std::string_view text, double& out) {
    text = input_trim(text);
    if (text.empty()) {
        return false;
    }
    const std::string text_copy(text);
    char* end = nullptr;
    const double value = std::strtod(text_copy.c_str(), &end);
    if (end != text_copy.c_str() + text_copy.size() || !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

inline bool parse_input_event(std::string_view spec, InputEvent& out) {
    spec = input_trim(spec);
    const size_t first = spec.find(',');
    if (first == std::string_view::npos) {
        return false;
    }
    double at = 0.0;
    if (!input_number(spec.substr(0, first), at) || at < 0.0) {
        return false;
    }
    const std::string_view rest = spec.substr(first + 1);
    const size_t second = rest.find(',');
    const std::string_view name = input_trim(rest.substr(0, second));
    double hold = 0.1;
    if (second != std::string_view::npos &&
        (!input_number(rest.substr(second + 1), hold) || hold <= 0.0)) {
        return false;
    }
    InputEvent event;
    event.at = at;
    event.hold = hold;
    MouseButton button = MouseButton::kLeft;
    if (mouse_from_name(name, button)) {
        event.mouse = true;
        event.button = button;
    } else {
        const Key key = key_from_name(name);
        if (key == Key::kUnknown) {
            return false;
        }
        event.key = key;
    }
    out = event;
    return true;
}

inline bool parse_pointer_event(std::string_view spec, InputEvent& out) {
    spec = input_trim(spec);
    const size_t first = spec.find(',');
    if (first == std::string_view::npos) {
        return false;
    }
    const size_t second = spec.find(',', first + 1);
    if (second == std::string_view::npos || spec.find(',', second + 1) != std::string_view::npos) {
        return false;
    }
    InputEvent event;
    event.pointer = true;
    if (!input_number(spec.substr(0, first), event.at) || event.at < 0.0 ||
        !input_number(spec.substr(first + 1, second - first - 1), event.x) ||
        !input_number(spec.substr(second + 1), event.y)) {
        return false;
    }
    out = event;
    return true;
}

class InputScript {
public:
    InputScript() = default;
    InputScript(const std::vector<std::string>& inputs, const std::vector<std::string>& pointers);

    // Seconds in the script are measured from this call (the loop start).
    void start(double now);
    // Applies the events whose windows contain `now` and prints each key/button edge
    // and pointer move once. `now` is the raw platform clock, never the pinned run clock.
    void update(double now, Window& window);

    [[nodiscard]] size_t size() const { return events_.size(); }

private:
    struct Entry {
        InputEvent event;
        bool pointer_done = false;
    };
    std::vector<Entry> events_;
    std::array<bool, static_cast<size_t>(Key::kKeyCount)> key_state_{};
    std::array<bool, 3> mouse_state_{};
    double start_ = 0.0;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_INPUT_SCRIPT_HPP
