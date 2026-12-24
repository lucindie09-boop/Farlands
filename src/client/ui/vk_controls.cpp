// The controls page's own half: reading the saved bindings and the command line, arming a row,
// catching the next key or button, and writing the result back to `user://v1_controls.cfg`.
//
// Split out of vk_hud.cpp when that file reached the line cap (SConstruct globs it like any
// other src/client source). The text moved as it was; what lives here is the capture, and what
// stays in vk_hud.cpp is the frame's key handling that calls it.

#include "src/client/ui/vk_hud.hpp"

#include "src/client/player/vk_actions.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

void Hud::startup_controls(const std::vector<std::string>& overrides,
                          const std::vector<std::string>& held_keys) {
    menu_.set_actions(&input_);
    // The file first, the command line after it: a run that says `--bind jump=Enter` gets that
    // binding whatever the player saved, and the file is still there for the run that says
    // nothing.
    input_.load_file();
    if (!overrides.empty()) {
        input_.apply_all(overrides);
    }
    // `--press`: a key held for the whole run, through the bindings. It is set after the
    // bindings so the run reads them the way the loop will.
    for (const std::string& name : held_keys) {
        const Key key = key_from_name(name);
        if (key == Key::kUnknown) {
            std::printf("[v1] press: no key '%s'\n", name.c_str());
            std::fflush(stdout);
            continue;
        }
        input_.set_virtual_key(key, true);
        std::printf("[v1] press: %s held\n", key_name(key));
        std::fflush(stdout);
    }
}

bool Hud::take_fly_toggle() const {
    return rebind_target_ == Action::kCount && input_.pressed(Action::kFlyToggle);
}

void Hud::arm_rebind(Action action, Window* window) {
    rebind_target_ = action;
    // The keys a player is holding when the row is armed are not the answer: only a key that
    // goes DOWN from here on is.
    for (int32_t i = 1; i < static_cast<int32_t>(Key::kKeyCount); ++i) {
        rebind_key_prev_[static_cast<size_t>(i)] = window->key_down(key_at(i));
    }
    rebind_mouse_prev_[0] = window->mouse_down(MouseButton::kLeft);
    rebind_mouse_prev_[1] = window->mouse_down(MouseButton::kRight);
    // The row prints the game's own `<Press>` while it waits, and the game clears the hint line
    // when a row is armed.
    menu_.set_armed_binding(bind_row_key(action));
    menu_.set_note("");
    std::printf("[v1] bind: press a key or a mouse button for %s, Escape cancels\n",
                action_name(action));
    std::fflush(stdout);
}

void Hud::update_rebind(Window* window) {
    if (window->key_down(Key::kEscape)) {
        std::printf("[v1] bind: %s keeps %s\n", action_name(rebind_target_),
                    input_.binding_name(rebind_target_));
        std::fflush(stdout);
        menu_.set_armed_binding("");
        rebind_target_ = Action::kCount;
        return;
    }
    for (int32_t i = 1; i < static_cast<int32_t>(Key::kKeyCount); ++i) {
        const Key key = key_at(i);
        const bool down = window->key_down(key);
        const auto index = static_cast<size_t>(i);
        if (down && !rebind_key_prev_[index]) {
            try_bind(Binding::of_key(key));
            return;
        }
        rebind_key_prev_[index] = down;
    }
    const MouseButton buttons[2] = {MouseButton::kLeft, MouseButton::kRight};
    for (size_t i = 0; i < 2; ++i) {
        const bool down = window->mouse_down(buttons[i]);
        if (down && !rebind_mouse_prev_[i]) {
            try_bind(Binding::of_mouse(buttons[i]));
            return;
        }
        rebind_mouse_prev_[i] = down;
    }
}

void Hud::try_bind(const Binding& binding) {
    Action conflict = Action::kCount;
    if (input_.bind(rebind_target_, binding, &conflict)) {
        std::printf("[v1] bind: %s = %s\n", action_name(rebind_target_), binding.name());
        input_.save_file();
        menu_.set_armed_binding("");
        menu_.set_note(std::string(action_name(rebind_target_)) + " = " + binding.name());
        rebind_target_ = Action::kCount;
        std::fflush(stdout);
        return;
    }
    if (conflict != Action::kCount) {
        // Refused, and the row stays armed: the player pressed a key another action already
        // has, and the answer to that is another key, not a closed screen. The game names the
        // key and the action that holds it on the page's own hint line.
        menu_.set_note(std::string(binding.name()) + " is already bound to " +
                       action_name(conflict));
        std::printf("[v1] bind: %s is already %s -- press another key\n", binding.name(),
                    action_name(conflict));
        std::fflush(stdout);
    }
}

} // namespace detail
} // namespace vk1
