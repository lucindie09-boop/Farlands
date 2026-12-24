#include "src/client/platform/vk_input_script.hpp"

#include "src/client/platform/vk_window.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

InputScript::InputScript(const std::vector<std::string>& inputs,
                         const std::vector<std::string>& pointers) {
    for (const std::string& spec : inputs) {
        InputEvent event;
        if (!parse_input_event(spec, event)) {
            std::fprintf(stderr, "vulkan_v1: --input wants seconds,Name[,hold], got '%s'\n",
                         spec.c_str());
            continue;
        }
        std::printf("[v1] input: at %.2f %s for %.2f s\n", event.at,
                    event.mouse ? mouse_name(event.button) : key_name(event.key), event.hold);
        std::fflush(stdout);
        events_.push_back(Entry{event, false});
    }
    for (const std::string& spec : pointers) {
        InputEvent event;
        if (!parse_pointer_event(spec, event)) {
            std::fprintf(stderr, "vulkan_v1: --pointer wants seconds,x,y, got '%s'\n",
                         spec.c_str());
            continue;
        }
        std::printf("[v1] input: at %.2f pointer to %.0f,%.0f\n", event.at, event.x, event.y);
        std::fflush(stdout);
        events_.push_back(Entry{event, false});
    }
}

void InputScript::start(double now) { start_ = now; }

void InputScript::update(double now, Window& window) {
    if (events_.empty()) {
        return;
    }
    const double t = now - start_;
    std::array<bool, static_cast<size_t>(Key::kKeyCount)> keys{};
    std::array<bool, 3> mouse{};
    for (Entry& entry : events_) {
        const InputEvent& event = entry.event;
        if (event.pointer) {
            if (t >= event.at && !entry.pointer_done) {
                entry.pointer_done = true;
                window.set_virtual_cursor(event.x, event.y);
                std::printf("[v1] input: pointer %.0f,%.0f\n", event.x, event.y);
                std::fflush(stdout);
            }
            continue;
        }
        if (t < event.at || t >= event.at + event.hold) {
            continue;
        }
        if (event.mouse) {
            const auto index = static_cast<size_t>(event.button);
            if (index < mouse.size()) {
                mouse[index] = true;
            }
        } else {
            const auto index = static_cast<size_t>(event.key);
            if (index < keys.size()) {
                keys[index] = true;
            }
        }
    }
    for (int32_t i = 1; i < static_cast<int32_t>(Key::kKeyCount); ++i) {
        const auto index = static_cast<size_t>(i);
        if (keys[index] == key_state_[index]) {
            continue;
        }
        key_state_[index] = keys[index];
        window.set_virtual_key(key_at(i), keys[index]);
        std::printf("[v1] input: %s %s\n", keys[index] ? "down" : "up", key_name(key_at(i)));
        std::fflush(stdout);
    }
    for (size_t i = 0; i < mouse.size(); ++i) {
        if (mouse[i] == mouse_state_[i]) {
            continue;
        }
        mouse_state_[i] = mouse[i];
        const auto button = static_cast<MouseButton>(i);
        window.set_virtual_mouse(button, mouse[i]);
        std::printf("[v1] input: %s %s\n", mouse[i] ? "down" : "up", mouse_name(button));
        std::fflush(stdout);
    }
}

} // namespace detail
} // namespace vk1
