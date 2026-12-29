#ifndef FARLANDS_VK_ACTIONS_HPP
#define FARLANDS_VK_ACTIONS_HPP

// -----------------------------------------------------------------------------
// V1's gameplay actions, and the bindings that drive them.
//
// The game asks Godot for `Input.is_action_pressed("jump")`; V1 has no engine to ask, so
// this is the same idea in plain C++: fourteen named actions, each with one binding, and a
// per-frame array of "down" and "pressed this frame" bits that the frame loop fills once and
// every reader asks. A touch or gamepad source can set those bits later without any reader
// changing, which is the reason the state is an array and not a call to the window.
//
// The names are the action ids, so a log line, a settings row and
// the action list say the same word. The bindings are kept in
// `user://settings.cfg` under `[controls]`, in the serialized event text `vk_actions_cfg.hpp`
// maps, so a rebind is shared with the settings file instead of living in a file of V1's. The
// older `user://v1_controls.cfg` is read once and imported, so an upgrade keeps its bindings. A
// missing line, an unknown action and an unknown key all fall back to the default and say so once
// -- a file that lost half its lines must not leave half the player unable to walk.
//
// The text form is the only form the file has, so `Binding::name` and `Binding::from_name`
// are the two functions a save and a load share, and the tests pin that they round trip.
//
// This header is engine-free and window-free on purpose: the parsing, the defaults and the
// conflict rule are tested by `tests/test_actions.cpp`, and only `poll`, `load_file` and
// `save_file` (vk_actions.cpp) touch the window or the disk.
// -----------------------------------------------------------------------------

#include "src/client/base/vk_keys.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vk1 {

// The fourteen bindable actions, in their default binding order.
enum class Action : uint8_t {
    kMoveForward = 0,
    kMoveBack,
    kMoveLeft,
    kMoveRight,
    kJump,
    kSprint,
    kSneak,
    kMouseLeft,
    kMouseRight,
    kFlyToggle,
    kToggleInventory,
    kDropItem,
    kToggleChat,
    kToggleThirdPerson,
    // The `wand_menu` action (middle mouse by default): it toggles the wand's build menu
    // while the wand is in hand.
    kWandMenu,
    // V1's own nine, and the one part of this enum the game does not have: `project.godot`
    // reads its hotbar digits in code (`KEY_1`..`KEY_9`) rather than through an action, but the
    // hotbar is a gameplay read, so it goes through this map like the rest and the digits become
    // bindable with it.
    kHotbar1,
    kHotbar2,
    kHotbar3,
    kHotbar4,
    kHotbar5,
    kHotbar6,
    kHotbar7,
    kHotbar8,
    kHotbar9,
    kCount,
};

// The action for hotbar slot `slot` (0..8), or kCount outside that range.
[[nodiscard]] inline Action hotbar_action(int32_t slot) {
    if (slot < 0 || slot > 8) {
        return Action::kCount;
    }
    return static_cast<Action>(static_cast<int32_t>(Action::kHotbar1) + slot);
}

inline constexpr int32_t kActionCount = static_cast<int32_t>(Action::kCount);

// The action's name: "move_forward", "mouse_click_left".
[[nodiscard]] inline const char* action_name(Action action) {
    switch (action) {
        case Action::kMoveForward: return "move_forward";
        case Action::kMoveBack: return "move_back";
        case Action::kMoveLeft: return "move_left";
        case Action::kMoveRight: return "move_right";
        case Action::kJump: return "jump";
        case Action::kSprint: return "sprint";
        case Action::kSneak: return "sneak";
        case Action::kMouseLeft: return "mouse_click_left";
        case Action::kMouseRight: return "mouse_click_right";
        case Action::kFlyToggle: return "fly_toggle";
        case Action::kToggleInventory: return "toggle_inventory";
        case Action::kDropItem: return "drop_item";
        case Action::kToggleChat: return "toggle_chat";
        case Action::kToggleThirdPerson: return "toggle_third_person";
        case Action::kWandMenu: return "wand_menu";
        case Action::kHotbar1: return "hotbar_1";
        case Action::kHotbar2: return "hotbar_2";
        case Action::kHotbar3: return "hotbar_3";
        case Action::kHotbar4: return "hotbar_4";
        case Action::kHotbar5: return "hotbar_5";
        case Action::kHotbar6: return "hotbar_6";
        case Action::kHotbar7: return "hotbar_7";
        case Action::kHotbar8: return "hotbar_8";
        case Action::kHotbar9: return "hotbar_9";
        case Action::kCount: break;
    }
    return "";
}

// The action a name means, or kCount for a name this build does not have.
[[nodiscard]] inline Action action_from_name(std::string_view name) {
    for (int32_t i = 0; i < kActionCount; ++i) {
        const auto action = static_cast<Action>(i);
        if (name == action_name(action)) {
            return action;
        }
    }
    return Action::kCount;
}

// A settings row's key for an action: "bind_jump". The menu's rows carry a key and nothing
// else, so the prefix is how a row says "this one is a binding" without a second row kind.
inline constexpr std::string_view kBindRowPrefix = "bind_";

[[nodiscard]] inline std::string bind_row_key(Action action) {
    return std::string(kBindRowPrefix) + action_name(action);
}

// The action a row key names, or kCount when the key is not a binding row. The Controls
// table names a row by its action (`move_forward`), and V1's older rows say
// `bind_move_forward`, so both spellings reach the same action.
[[nodiscard]] inline Action action_from_row_key(std::string_view key) {
    if (key.substr(0, kBindRowPrefix.size()) == kBindRowPrefix) {
        return action_from_name(key.substr(kBindRowPrefix.size()));
    }
    return action_from_name(key);
}

// One key or one mouse button. A binding is never both, and never empty: `valid()` is what a
// caller checks before it stores one.
struct Binding {
    bool mouse = false;
    Key key = Key::kUnknown;
    MouseButton button = MouseButton::kLeft;

    [[nodiscard]] static constexpr Binding of_key(Key key) {
        Binding binding;
        binding.key = key;
        return binding;
    }
    [[nodiscard]] static constexpr Binding of_mouse(MouseButton button) {
        Binding binding;
        binding.mouse = true;
        binding.button = button;
        return binding;
    }
    [[nodiscard]] bool valid() const { return mouse || key != Key::kUnknown; }
    // The text form: "W", "LeftShift", "Mouse:Left".
    [[nodiscard]] const char* name() const {
        return mouse ? mouse_name(button) : key_name(key);
    }
    // The binding a name means. False for a name that is neither a key nor a button.
    [[nodiscard]] static bool from_name(std::string_view name, Binding& out) {
        MouseButton button = MouseButton::kLeft;
        if (mouse_from_name(name, button)) {
            out = of_mouse(button);
            return true;
        }
        const Key key = key_from_name(name);
        if (key == Key::kUnknown) {
            return false;
        }
        out = of_key(key);
        return true;
    }
    [[nodiscard]] bool operator==(const Binding& other) const {
        if (mouse != other.mouse) {
            return false;
        }
        return mouse ? button == other.button : key == other.key;
    }
};

// The default binding table, matching `project.godot`: sprint is LeftControl and sneak is
// LeftShift. `--bind sprint=LeftShift --bind sneak=LeftCtrl` swaps them without a rebuild.
struct ActionDefault {
    Action action;
    Binding binding;
};

inline constexpr ActionDefault kActionDefaults[] = {
    {Action::kMoveForward, Binding::of_key(Key::kW)},
    {Action::kMoveBack, Binding::of_key(Key::kS)},
    {Action::kMoveLeft, Binding::of_key(Key::kA)},
    {Action::kMoveRight, Binding::of_key(Key::kD)},
    {Action::kJump, Binding::of_key(Key::kSpace)},
    {Action::kSprint, Binding::of_key(Key::kLeftControl)},
    {Action::kSneak, Binding::of_key(Key::kLeftShift)},
    {Action::kMouseLeft, Binding::of_mouse(MouseButton::kLeft)},
    {Action::kMouseRight, Binding::of_mouse(MouseButton::kRight)},
    {Action::kFlyToggle, Binding::of_key(Key::kF)},
    {Action::kToggleInventory, Binding::of_key(Key::kE)},
    {Action::kDropItem, Binding::of_key(Key::kQ)},
    {Action::kToggleChat, Binding::of_key(Key::kT)},
    {Action::kToggleThirdPerson, Binding::of_key(Key::kF5)},
    {Action::kWandMenu, Binding::of_mouse(MouseButton::kMiddle)},
    {Action::kHotbar1, Binding::of_key(Key::k1)},
    {Action::kHotbar2, Binding::of_key(Key::k2)},
    {Action::kHotbar3, Binding::of_key(Key::k3)},
    {Action::kHotbar4, Binding::of_key(Key::k4)},
    {Action::kHotbar5, Binding::of_key(Key::k5)},
    {Action::kHotbar6, Binding::of_key(Key::k6)},
    {Action::kHotbar7, Binding::of_key(Key::k7)},
    {Action::kHotbar8, Binding::of_key(Key::k8)},
    {Action::kHotbar9, Binding::of_key(Key::k9)},
};

// The map: fourteen bindings and this frame's state. Copyable and cheap; the frame loop owns
// one and hands it to everything that reads input.
class ActionMap {
public:
    ActionMap() { reset_to_defaults(); }

    // Every action back to its default. What the menu's Reset All row calls.
    void reset_to_defaults() {
        for (int32_t i = 0; i < kActionCount; ++i) {
            bindings_[static_cast<size_t>(i)] = Binding{};
        }
        for (const ActionDefault& entry : kActionDefaults) {
            bindings_[static_cast<size_t>(entry.action)] = entry.binding;
        }
    }

    // One action back to its default: the undo beside a binding row.
    void reset_action(Action action) {
        if (!in_range(action)) return;
        for (const ActionDefault& entry : kActionDefaults) {
            if (entry.action != action) continue;
            bindings_[static_cast<size_t>(action)] = entry.binding;
            return;
        }
        bindings_[static_cast<size_t>(action)] = Binding{};
    }

    [[nodiscard]] Binding binding(Action action) const {
        return in_range(action) ? bindings_[static_cast<size_t>(action)] : Binding{};
    }
    [[nodiscard]] const char* binding_name(Action action) const { return binding(action).name(); }

    // Gives `action` the binding, unless another action already has it. A conflict is
    // refused and named: two actions on one key is a player who cannot tell which one fired,
    // and the controls screen refuses it the same way.
    bool bind(Action action, Binding binding, Action* conflict = nullptr) {
        if (conflict != nullptr) {
            *conflict = Action::kCount;
        }
        if (!in_range(action) || !binding.valid()) {
            return false;
        }
        for (int32_t i = 0; i < kActionCount; ++i) {
            const auto other = static_cast<Action>(i);
            if (other != action && bindings_[static_cast<size_t>(i)] == binding) {
                if (conflict != nullptr) {
                    *conflict = other;
                }
                return false;
            }
        }
        bindings_[static_cast<size_t>(action)] = binding;
        return true;
    }

    // A set of `action=Name` lines, as the file and `--bind` write them. Applied together,
    // which is what makes a swap possible: `sprint=LeftCtrl` and `sneak=LeftShift` in one
    // call is a legal exchange, while the same two lines one at a time are each a conflict
    // with the action the other is about to leave. Every line that does not apply leaves its
    // action as it was and is counted, which is what "falls back and logs once" means.
    int32_t apply_all(const std::vector<std::string>& lines) {
        std::vector<std::pair<Action, Binding>> pairs;
        int32_t rejected = 0;
        for (const std::string& text : lines) {
            const std::string_view line = trim(text);
            if (line.empty() || line.front() == '#') {
                continue;
            }
            const size_t equals = line.find('=');
            const Action action = equals == std::string_view::npos || equals == 0
                                      ? Action::kCount
                                      : action_from_name(trim(line.substr(0, equals)));
            Binding binding;
            const bool named = equals != std::string_view::npos && equals + 1 < line.size() &&
                               Binding::from_name(trim(line.substr(equals + 1)), binding);
            if (action == Action::kCount) {
                std::printf("[v1] bind: '%s' names no action this build has\n",
                            std::string(line).c_str());
                ++rejected;
                continue;
            }
            if (!named) {
                std::printf("[v1] bind: %s has no such key or button ('%s')\n",
                            action_name(action), std::string(line).c_str());
                ++rejected;
                continue;
            }
            pairs.emplace_back(action, binding);
        }

        // Every pair goes into a copy first, then each one is checked against the whole: a
        // binding two actions would share is refused for the newcomer and both keep what
        // they had, so no action is ever left unable to fire.
        std::array<Binding, static_cast<size_t>(kActionCount)> next = bindings_;
        for (const auto& pair : pairs) {
            next[static_cast<size_t>(pair.first)] = pair.second;
        }
        for (const auto& pair : pairs) {
            const auto index = static_cast<size_t>(pair.first);
            bool clash = false;
            for (int32_t i = 0; i < kActionCount; ++i) {
                if (i != static_cast<int32_t>(index) && next[static_cast<size_t>(i)] == next[index]) {
                    clash = true;
                    break;
                }
            }
            if (clash) {
                std::printf("[v1] bind: %s is already taken, so %s keeps %s\n", next[index].name(),
                            action_name(pair.first), bindings_[index].name());
                next[index] = bindings_[index];
                ++rejected;
            }
        }
        for (int32_t i = 0; i < kActionCount; ++i) {
            const auto index = static_cast<size_t>(i);
            if (!(bindings_[index] == next[index])) {
                std::printf("[v1] bind: %s = %s\n", action_name(static_cast<Action>(i)),
                            next[index].name());
                std::fflush(stdout);
            }
            bindings_[index] = next[index];
        }
        return rejected;
    }

    // A whole file: one line an action, `#` a comment, blank lines ignored.
    int32_t load_text(std::string_view text) {
        std::vector<std::string> lines;
        size_t start = 0;
        while (start <= text.size()) {
            size_t end = text.find('\n', start);
            if (end == std::string_view::npos) {
                end = text.size();
            }
            lines.emplace_back(text.substr(start, end - start));
            start = end + 1;
        }
        return apply_all(lines);
    }

    // The file's own text: a comment, then one line an action in the enum's order.
    [[nodiscard]] std::string to_text() const {
        std::string out = "# V1 controls. One line an action: action=Binding.\n";
        for (int32_t i = 0; i < kActionCount; ++i) {
            const auto action = static_cast<Action>(i);
            out += action_name(action);
            out += '=';
            out += binding_name(action);
            out += '\n';
        }
        return out;
    }

    // This frame's state. `down` is held, `pressed` is the frame it went down on.
    [[nodiscard]] bool down(Action action) const {
        return in_range(action) && down_[static_cast<size_t>(action)];
    }
    [[nodiscard]] bool pressed(Action action) const {
        return in_range(action) && pressed_[static_cast<size_t>(action)];
    }
    // A source that is not the window (a script, a pad, a touch) sets the bits itself.
    void set_down(Action action, bool down) {
        if (!in_range(action)) {
            return;
        }
        const auto index = static_cast<size_t>(action);
        pressed_[index] = down && !down_[index];
        down_[index] = down;
    }

    // Fills the state from the window: one read a binding, and the press edge from the
    // previous frame. Defined in vk_actions.cpp, which is the only part that knows the window.
    void poll(const class Window& window);

    // While a text field owns the keyboard (the chat box, a search row), the
    // caller sets this before poll: `down` keeps tracking so a key held
    // through the field never reads as a fresh press later, but no `pressed`
    // edge is reported — typing "f" must not toggle fly. The frame loop
    // re-evaluates it every frame.
    void set_edges_suppressed(bool suppressed) { edges_suppressed_ = suppressed; }

    // A key the window is not reporting, held as if a hand were on it: `--press W` for a
    // scripted run, and the same door a pad or a touch source will use. It goes through the
    // bindings like any other key, so `--press Enter` fires only when something is bound to
    // Enter, which is what makes a rebinding checkable without a keyboard.
    void set_virtual_key(Key key, bool down) {
        const auto index = static_cast<size_t>(key);
        if (key != Key::kUnknown && index < virtual_keys_.size()) {
            virtual_keys_[index] = down;
        }
    }
    // Whether a virtual source holds this key. F3 is read straight off the window, so a key the
    // window never saw needs this to reach the same read: `--press F3` opens the panel.
    [[nodiscard]] bool virtual_key_down(Key key) const {
        const auto index = static_cast<size_t>(key);
        return key != Key::kUnknown && index < virtual_keys_.size() && virtual_keys_[index];
    }

    // `user://settings.cfg`, whose `[controls]` section holds the bindings now: read at
    // startup, written after every rebind. Every other line of the file is kept as it was, so the
    // write cannot cost a setting.
    static constexpr const char* kFilePath = "user://settings.cfg";
    // The file V1 wrote before this one: read once, when `settings.cfg` has no bindings yet.
    static constexpr const char* kLegacyFilePath = "user://v1_controls.cfg";
    // False when there was no file at all (a first run, which is not an error).
    bool load_file();
    bool save_file() const;

private:
    [[nodiscard]] static bool in_range(Action action) {
        return static_cast<int32_t>(action) < kActionCount;
    }
    [[nodiscard]] static std::string_view trim(std::string_view text) {
        while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r')) {
            text.remove_prefix(1);
        }
        while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) {
            text.remove_suffix(1);
        }
        return text;
    }

    std::array<Binding, static_cast<size_t>(kActionCount)> bindings_{};
    std::array<bool, static_cast<size_t>(kActionCount)> down_{};
    std::array<bool, static_cast<size_t>(kActionCount)> pressed_{};
    std::array<bool, static_cast<size_t>(Key::kKeyCount)> virtual_keys_{};
    bool edges_suppressed_ = false;
};

} // namespace vk1

#endif // FARLANDS_VK_ACTIONS_HPP
