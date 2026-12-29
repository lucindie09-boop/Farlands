#ifndef FARLANDS_VK_KEYS_HPP
#define FARLANDS_VK_KEYS_HPP

// -----------------------------------------------------------------------------
// The key and mouse-button names, and the text a binding is written in.
//
// This header is the window seam's own list of keys, split out of vk_window.hpp so that it
// can be read (and tested) without Vulkan: the action map names a binding with these names,
// the backend answers them, and a probe can print one.
//
// A name is what a person types in `user://v1_controls.cfg` or after `--bind`: "W", "Space",
// "LeftShift", "F5", "Mouse:Left". `key_name` and `key_from_name` are the only two places
// that spelling lives, and a name that does not round trip is a name that cannot be saved.
//
// The enum is contiguous from `kSpace` to `k9` so that "every key" is a loop, which is what
// the rebind capture needs: while a row is armed, any key can become the binding.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <string_view>

namespace vk1 {

enum class Key : uint8_t {
    kUnknown = 0,
    kSpace,
    kEscape,
    kEnter,
    kKeypadEnter,
    kTab,
    kBackspace,
    kSlash,
    kLeftBracket,
    kRightBracket,
    kUp,
    kDown,
    kLeft,
    kRight,
    kLeftShift,
    kLeftControl,
    kA,
    // The pose adjuster's mode cycle, on B (`viewmodel_hud.cpp`). No action is
    // bound to it, so it costs the walk nothing.
    kB,
    // C, V and X are the chat line's clipboard keys (`vk_chat.cpp`): copy,
    // paste and cut, read with LeftControl held. Like B they are keys, not
    // actions.
    kC,
    kD,
    kE,
    kF,
    // G is the goblin tool's key (`goblin_spawn`, tool_loader.cpp), H the hitbox overlay's
    // half of F3+H, and P the debug report's page key while F3 is up. None is an ActionMap
    // action either: they are read as keys, with their own gates.
    kG,
    kH,
    // K is the pose clone's own key (`pose_clone_toggle`, tool_loader.cpp), L the path
    // overlay's waypoint toggle -- both read as keys, like P, with their own gates.
    kK,
    kL,
    kP,
    kQ,
    kS,
    kT,
    kW,
    // Screen Blur's switch, on N (`ShaderOverlay::handle_input`).
    kN,
    // The Skin Maker's undo, Ctrl+Z (`skin_preview.cpp`'s _input). Read as a
    // key like G/H/K/L, gated to the maker's own page.
    kZ,
    kV,
    kX,
    kF1,
    kF2,
    kF3,
    kF4,
    kF5,
    // F12 is the viewmodel's pose adjuster (`vk_viewmodel_pose.cpp`), its dev key.
    // It sits before the digits, which have to stay contiguous for the hotbar.
    kF12,
    // Contiguous on purpose: the hotbar reads `Key::k1 + slot`, and `key_digit`
    // is the one place that arithmetic is written.
    k1,
    k2,
    k3,
    k4,
    k5,
    k6,
    k7,
    k8,
    k9,
    kKeyCount,
};

// The key for hotbar slot `index` (0..8), or kUnknown outside that range.
[[nodiscard]] constexpr Key key_digit(int32_t index) {
    if (index < 0 || index > 8) {
        return Key::kUnknown;
    }
    return static_cast<Key>(static_cast<int32_t>(Key::k1) + index);
}

// The key at `index` in the enum's own order, for a loop over every key. kUnknown at the
// ends, so a caller that walks past the last key stops rather than inventing one.
[[nodiscard]] constexpr Key key_at(int32_t index) {
    if (index <= 0 || index >= static_cast<int32_t>(Key::kKeyCount)) {
        return Key::kUnknown;
    }
    return static_cast<Key>(index);
}

enum class MouseButton : uint8_t { kLeft = 0, kRight = 1, kMiddle = 2 };

namespace detail {

struct KeyName {
    Key key;
    const char* name;
};

// The one spelling each key has. An alias a person might type ("Shift", "Ctrl", "Return")
// is accepted by `key_from_name` but never printed.
inline constexpr KeyName kKeyNames[] = {
    {Key::kSpace, "Space"},           {Key::kEscape, "Escape"},
    {Key::kEnter, "Enter"},           {Key::kKeypadEnter, "KeypadEnter"},
    {Key::kTab, "Tab"},               {Key::kBackspace, "Backspace"},
    {Key::kSlash, "Slash"},           {Key::kLeftBracket, "LeftBracket"},
    {Key::kRightBracket, "RightBracket"}, {Key::kUp, "Up"},
    {Key::kDown, "Down"},             {Key::kLeft, "Left"},
    {Key::kRight, "Right"},           {Key::kLeftShift, "LeftShift"},
    {Key::kLeftControl, "LeftControl"}, {Key::kA, "A"},
    {Key::kD, "D"},                   {Key::kE, "E"},
    {Key::kF, "F"},                   {Key::kG, "G"},
    {Key::kH, "H"},                   {Key::kK, "K"},
    {Key::kL, "L"},                   {Key::kP, "P"},
    {Key::kQ, "Q"},
    {Key::kS, "S"},                   {Key::kT, "T"},
    {Key::kW, "W"},                   {Key::kN, "N"},   {Key::kZ, "Z"},
    {Key::kV, "V"},                   {Key::kX, "X"},
    {Key::kF1, "F1"},                 {Key::kF2, "F2"},                 {Key::kF12, "F12"},
    {Key::kB, "B"},
    {Key::kC, "C"},
    {Key::kF3, "F3"},                 {Key::kF4, "F4"},
    {Key::kF5, "F5"},
    {Key::k1, "1"},                   {Key::k2, "2"},
    {Key::k3, "3"},                   {Key::k4, "4"},
    {Key::k5, "5"},                   {Key::k6, "6"},
    {Key::k7, "7"},                   {Key::k8, "8"},
    {Key::k9, "9"},
};

struct KeyAlias {
    const char* alias;
    Key key;
};

// A person types these; V1 prints the column above. "LeftCtrl" is here because "LeftControl" is
// a mouthful and every other table calls it the left Ctrl.
inline constexpr KeyAlias kKeyAliases[] = {
    {"Shift", Key::kLeftShift},    {"Ctrl", Key::kLeftControl},
    {"Control", Key::kLeftControl}, {"LeftCtrl", Key::kLeftControl},
    {"Return", Key::kEnter},        {"Spacebar", Key::kSpace},
};

} // namespace detail

// "W", "Space", ... and "Unknown" for a key with no name (never for a real binding).
[[nodiscard]] inline const char* key_name(Key key) {
    for (const detail::KeyName& entry : detail::kKeyNames) {
        if (entry.key == key) {
            return entry.name;
        }
    }
    return "Unknown";
}

// The key a name means, or kUnknown. An exact name first, then a person's alias.
[[nodiscard]] inline Key key_from_name(std::string_view name) {
    for (const detail::KeyName& entry : detail::kKeyNames) {
        if (name == entry.name) {
            return entry.key;
        }
    }
    for (const detail::KeyAlias& alias : detail::kKeyAliases) {
        if (name == alias.alias) {
            return alias.key;
        }
    }
    return Key::kUnknown;
}

// "Mouse:Left" / "Mouse:Right" / "Mouse:Middle", which is the same text a binding is
// written in. Middle is the `wand_menu` button; nothing is bound to it until the
// wand menu exists, but the name has to round trip for the day it does.
[[nodiscard]] inline const char* mouse_name(MouseButton button) {
    switch (button) {
        case MouseButton::kLeft: return "Mouse:Left";
        case MouseButton::kRight: return "Mouse:Right";
        case MouseButton::kMiddle: return "Mouse:Middle";
    }
    return "Mouse:Left";
}

// The button a "Mouse:..." name means. False for anything else, so a caller can tell a
// button name from a key name.
[[nodiscard]] inline bool mouse_from_name(std::string_view name, MouseButton& out) {
    if (name == "Mouse:Left") {
        out = MouseButton::kLeft;
        return true;
    }
    if (name == "Mouse:Right") {
        out = MouseButton::kRight;
        return true;
    }
    if (name == "Mouse:Middle") {
        out = MouseButton::kMiddle;
        return true;
    }
    return false;
}

} // namespace vk1

#endif // FARLANDS_VK_KEYS_HPP
