#ifndef FARLANDS_VK_ACTIONS_CFG_HPP
#define FARLANDS_VK_ACTIONS_CFG_HPP

// -----------------------------------------------------------------------------
// The bindings in `settings.cfg`.
//
// The game writes one `[controls]` line per action, its value the serialized events
// (`settings_menu_save.cpp:111-113`, `serialize_action_events` in
// `settings_menu_controls.cpp:310`): a Godot `Array` of strings, `"k:<keycode>:<physical>"` for a
// key and `"m:<button_index>"` for a mouse button. ConfigFile writes that array as
// `move_forward=["k:87:87"]`.
//
// This header is the two-way translation between that text and V1's `Binding`: the Godot keycodes
// for the keys V1 has, the button indices, the value's text and the section's place in a file that
// holds the other settings beside it. A rebind is then a line the settings file carries and a
// line V1 reads, which is the point of the row in `docs/archive/v1-missing.md`.
//
// Header-only and window-free like `vk_actions.hpp`: the parse, the format and the merge are
// nothing a GPU or a file is needed for.
// -----------------------------------------------------------------------------

#include "src/client/base/vk_actions.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vk1 {
namespace controls_cfg {

// The settings file: `SettingsMenu`'s own path.
inline constexpr const char* kSettingsPath = "user://settings.cfg";
// The file V1 wrote before this: read once, when the current file has no `[controls]` yet.
inline constexpr const char* kLegacyPath = "user://v1_controls.cfg";
// The section `ConfigFile` keeps the bindings under.
inline constexpr std::string_view kSection = "controls";

// Godot's `Key` values. A printable key is its ASCII code; every other key is `1 << 22` plus its
// place in Godot's `keycodes.hpp`. The order there is LEFT, UP, RIGHT, DOWN, then SHIFT, CTRL,
// META, ALT, and the function keys at `0x1C` onwards, which is what these numbers are.
inline constexpr int64_t kGodotSpecial = 1 << 22;

// The Godot keycode for a key this map has, or 0 for one it does not.
[[nodiscard]] inline int64_t godot_keycode(Key key) {
    switch (key) {
        case Key::kSpace: return 32;
        case Key::kB: return 'B';
        case Key::kEscape: return kGodotSpecial + 0x01;
        case Key::kTab: return kGodotSpecial + 0x02;
        case Key::kBackspace: return kGodotSpecial + 0x04;
        case Key::kEnter: return kGodotSpecial + 0x05;
        case Key::kKeypadEnter: return kGodotSpecial + 0x06;
        case Key::kLeft: return kGodotSpecial + 0x0F;
        case Key::kUp: return kGodotSpecial + 0x10;
        case Key::kRight: return kGodotSpecial + 0x11;
        case Key::kDown: return kGodotSpecial + 0x12;
        case Key::kLeftShift: return kGodotSpecial + 0x15;
        case Key::kLeftControl: return kGodotSpecial + 0x16;
        case Key::kF1: return kGodotSpecial + 0x1C;
        case Key::kF2: return kGodotSpecial + 0x1D;
        case Key::kF3: return kGodotSpecial + 0x1E;
        case Key::kF4: return kGodotSpecial + 0x1F;
        case Key::kF5: return kGodotSpecial + 0x20;
        // F12 (a rebind can name it); the key also drives the pose adjuster.
        case Key::kF12: return kGodotSpecial + 0x27;
        // The printable keys are their own ASCII codes, which is Godot's rule too.
        case Key::kSlash: return '/';
        case Key::kLeftBracket: return '[';
        case Key::kRightBracket: return ']';
        case Key::kA: return 'A';
        case Key::kC: return 'C';
        case Key::kD: return 'D';
        case Key::kE: return 'E';
        case Key::kF: return 'F';
        case Key::kG: return 'G';
        case Key::kH: return 'H';
        case Key::kK: return 'K';
        case Key::kL: return 'L';
        case Key::kP: return 'P';
        case Key::kZ: return 'Z';
        case Key::kQ: return 'Q';
        case Key::kS: return 'S';
        case Key::kT: return 'T';
        case Key::kW: return 'W';
        case Key::kN: return 'N';
        case Key::kV: return 'V';
        case Key::kX: return 'X';
        case Key::k1: return '1';
        case Key::k2: return '2';
        case Key::k3: return '3';
        case Key::k4: return '4';
        case Key::k5: return '5';
        case Key::k6: return '6';
        case Key::k7: return '7';
        case Key::k8: return '8';
        case Key::k9: return '9';
        case Key::kUnknown:
        case Key::kKeyCount: break;
    }
    return 0;
}

// The key a Godot keycode means, or false for one this map has no key for.
[[nodiscard]] inline bool key_from_godot(int64_t code, Key& out) {
    for (int32_t i = 1; i < static_cast<int32_t>(Key::kKeyCount); ++i) {
        const auto key = static_cast<Key>(i);
        if (godot_keycode(key) == code) {
            out = key;
            return true;
        }
    }
    return false;
}

// Godot's `MouseButton`: LEFT 1, RIGHT 2, MIDDLE 3. V1's enum counts from zero and has left and
// right only, so the button is one more than V1's value.
[[nodiscard]] inline int64_t godot_button(MouseButton button) {
    return static_cast<int64_t>(button) + 1;
}

[[nodiscard]] inline bool mouse_from_godot(int64_t index, MouseButton& out) {
    switch (index) {
        case 1: out = MouseButton::kLeft; return true;
        case 2: out = MouseButton::kRight; return true;
        default: break;
    }
    return false;
}

// The value text `ConfigFile` writes for one binding: `["k:87:87"]`, `["m:1"]`. Empty for
// a binding with no Godot code.
[[nodiscard]] inline std::string format_value(const Binding& binding) {
    if (!binding.valid()) return std::string();
    if (binding.mouse) {
        return std::string("[\"m:") + std::to_string(godot_button(binding.button)) + "\"]";
    }
    const int64_t code = godot_keycode(binding.key);
    if (code == 0) return std::string();
    // The game sets both the keycode and the physical keycode to the same value
    // (`serialize_action_events`), so one number is written twice and either reads back.
    const std::string number = std::to_string(code);
    return std::string("[\"k:") + number + ":" + number + "\"]";
}

// The digits that follow `at` in `text`, as a number. False when there are none.
[[nodiscard]] inline bool read_number(std::string_view text, size_t& at, int64_t& out) {
    out = 0;
    bool any = false;
    while (at < text.size() && text[at] >= '0' && text[at] <= '9') {
        out = out * 10 + (text[at] - '0');
        any = true;
        ++at;
    }
    return any;
}

// The first binding a stored value names. A value the game wrote holds one event a string, and a
// file a person edited may hold none.
[[nodiscard]] inline bool parse_value(std::string_view value, Binding& out) {
    for (size_t i = 0; i + 1 < value.size(); ++i) {
        if (value[i + 1] != ':' || (value[i] != 'k' && value[i] != 'm')) continue;
        const bool mouse = value[i] == 'm';
        size_t at = i + 2;
        int64_t first = 0;
        if (!read_number(value, at, first)) continue;
        if (mouse) {
            MouseButton button = MouseButton::kLeft;
            if (!mouse_from_godot(first, button)) return false;
            out = Binding::of_mouse(button);
            return true;
        }
        // `k:<keycode>:<physical>`. The physical keycode is the one the game prefers, and it is
        // zero in the project's own defaults, so a zero falls back to the keycode.
        if (at < value.size() && value[at] == ':') {
            ++at;
            int64_t physical = 0;
            Key key = Key::kUnknown;
            if (read_number(value, at, physical) && physical != 0 &&
                key_from_godot(physical, key)) {
                out = Binding::of_key(key);
                return true;
            }
        }
        Key key = Key::kUnknown;
        if (!key_from_godot(first, key)) return false;
        out = Binding::of_key(key);
        return true;
    }
    return false;
}

// Every `key=value` line of one section, in the file's order. The section ends at the next
// `[...]` line, so a binding's line can never be read out of the settings beside it.
[[nodiscard]] inline std::vector<std::pair<std::string, std::string>> section_entries(
        std::string_view text, std::string_view section) {
    std::vector<std::pair<std::string, std::string>> out;
    bool inside = false;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        std::string_view line =
            end == std::string_view::npos ? text.substr(start) : text.substr(start, end - start);
        start = end == std::string_view::npos ? text.size() + 1 : end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
        if (line.empty() || line.front() == '#' || line.front() == ';') continue;
        if (line.size() >= 2 && line.front() == '[' && line.back() == ']') {
            line.remove_prefix(1);
            line.remove_suffix(1);
            inside = line == section;
            continue;
        }
        if (!inside) continue;
        const size_t equals = line.find('=');
        if (equals == std::string_view::npos || equals == 0) continue;
        std::string_view key = line.substr(0, equals);
        while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.remove_suffix(1);
        out.emplace_back(std::string(key), std::string(line.substr(equals + 1)));
    }
    return out;
}

// True when the file holds the section at all, which is what decides the one-time import.
[[nodiscard]] inline bool has_section(std::string_view text, std::string_view section) {
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        std::string_view line =
            end == std::string_view::npos ? text.substr(start) : text.substr(start, end - start);
        start = end == std::string_view::npos ? text.size() + 1 : end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.size() >= 2 && line.front() == '[' && line.back() == ']') {
            line.remove_prefix(1);
            line.remove_suffix(1);
            if (line == section) return true;
        }
    }
    return false;
}

// The bindings a file's section names, as `action=Name` lines: the text `ActionMap::apply_all`
// already takes, so a read file goes through the same conflict rule a `--bind` does. A line naming
// an action this build has not is left for the game; a line naming one it has, with a key or
// button V1 cannot hold, is counted in `rejected` and keeps its default.
[[nodiscard]] inline std::vector<std::string> binding_lines(std::string_view text,
                                                           int32_t* rejected = nullptr) {
    std::vector<std::string> lines;
    if (rejected != nullptr) *rejected = 0;
    for (const auto& entry : section_entries(text, kSection)) {
        const Action action = action_from_name(entry.first);
        // A line the game has and this map has not (the wand's middle click, the pose clone) is
        // not an error: it stays in the file for the game, and V1 leaves it alone.
        if (action == Action::kCount) continue;
        Binding binding;
        if (!parse_value(entry.second, binding)) {
            if (rejected != nullptr) ++*rejected;
            continue;
        }
        lines.emplace_back(std::string(action_name(action)) + "=" + binding.name());
    }
    return lines;
}

// The section V1 writes: `[controls]` after a blank line, then one action a line in the enum's
// order. An action whose binding has no Godot code is left out rather than written as a value the
// game could not read.
[[nodiscard]] inline std::string section_text(const ActionMap& map) {
    std::string out = "\n[";
    out += kSection;
    out += "]\n";
    for (int32_t i = 0; i < kActionCount; ++i) {
        const auto action = static_cast<Action>(i);
        const std::string value = format_value(map.binding(action));
        if (value.empty()) continue;
        out += action_name(action);
        out += '=';
        out += value;
        out += '\n';
    }
    return out;
}

// The file's own text without its `[controls]` section: every line the other settings live on is
// kept as it was, so writing the bindings does not lose a setting.
[[nodiscard]] inline std::string without_section(std::string_view text) {
    std::string out;
    bool inside = false;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        const std::string_view line =
            end == std::string_view::npos ? text.substr(start) : text.substr(start, end - start);
        start = end == std::string_view::npos ? text.size() + 1 : end + 1;
        std::string_view bare = line;
        if (!bare.empty() && bare.back() == '\r') bare.remove_suffix(1);
        if (bare.size() >= 2 && bare.front() == '[' && bare.back() == ']') {
            std::string_view name = bare;
            name.remove_prefix(1);
            name.remove_suffix(1);
            inside = name == kSection;
            if (inside) continue;
        }
        if (inside) continue;
        out.append(line);
        if (end != std::string_view::npos) out += '\n';
    }
    // A file that ended in the section's lines ends with a newline, so the appended section starts
    // on its own line rather than on the last setting's.
    if (!out.empty() && out.back() != '\n') out += '\n';
    return out;
}

} // namespace controls_cfg
} // namespace vk1

#endif // FARLANDS_VK_ACTIONS_CFG_HPP
