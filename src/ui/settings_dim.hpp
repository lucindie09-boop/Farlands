#ifndef FARLANDS_UI_SETTINGS_DIM_HPP
#define FARLANDS_UI_SETTINGS_DIM_HPP

// -----------------------------------------------------------------------------
// Which rows go dim because the switch they depend on is off, without a screen.
//
// The game's half is `src/godot_bindings/settings_menu_graphics.cpp:97-126`: `tag_needs` stores
// a list of parent keys on a row's control, and `repaint_needs` sets the control's alpha to
// `kDependentAlpha` (0.55) when ANY parent is off, back to 1.0 when all of them are on. A bool
// parent is on when it is true; a number parent is on when it is not zero.
//
// The relations exist only inside two Godot builders, so this header is the table itself, once,
// for every client: `src/godot_bindings/settings_menu_pages_sections.cpp:76-259` is where it
// was read from. A dimmed row stays usable -- dim is a hint, not a disable -- so nothing here
// refuses an edit; it only answers whether the row is drawn dim.
//
// A parent the caller cannot find is treated as ON: a missing row must not dim a row nobody
// asked about.
//
// Engine-free: keys and booleans. The menu passes its own reader in, and the test passes a map.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <string_view>

namespace farlands::ui::dim {

// The game's `kDependentAlpha`.
inline constexpr float kAlpha = 0.55f;

// One parent a row needs on. A row may appear several times: then every parent must be on.
struct Requirement {
    std::string_view child;
    std::string_view parent;
};

// The table, in the builders' order. Crosshair first, then the block outline and its overlay.
inline constexpr Requirement kRequirements[] = {
    // Crosshair: the cross's look and its pulse depend on the cross being drawn at all.
    {"cross_color", "cross_enabled"},
    {"cross_length", "cross_enabled"},
    {"cross_thickness", "cross_enabled"},
    {"cross_opacity", "cross_enabled"},
    {"cross_spacing", "cross_enabled"},
    {"cross_rotation", "cross_enabled"},
    {"top_line_enabled", "cross_enabled"},
    {"cross_contrast", "cross_enabled"},
    // The dot's own rows depend on the dot.
    {"dot_color", "dot_enabled"},
    {"dot_size", "dot_enabled"},
    {"dot_opacity", "dot_enabled"},
    {"dot_rotation", "dot_enabled"},
    {"cross_dot_collision", "dot_enabled"},
    {"dot_contrast", "dot_enabled"},
    // The outline: its look and its pulse switch. The pulse's numbers need both.
    {"outline_color", "outline_enabled"},
    {"outline_thickness", "outline_enabled"},
    {"outline_opacity", "outline_enabled"},
    {"outline_pulse_enabled", "outline_enabled"},
    {"outline_pulse_speed", "outline_enabled"},
    {"outline_pulse_speed", "outline_pulse_enabled"},
    {"outline_pulse_min_opacity", "outline_enabled"},
    {"outline_pulse_min_opacity", "outline_pulse_enabled"},
    {"outline_pulse_max_opacity", "outline_enabled"},
    {"outline_pulse_max_opacity", "outline_pulse_enabled"},
    // The overlay, and its pulse, the same way.
    {"fill_color", "fill_enabled"},
    {"fill_opacity", "fill_enabled"},
    {"fill_pulse_enabled", "fill_enabled"},
    {"fill_pulse_speed", "fill_enabled"},
    {"fill_pulse_speed", "fill_pulse_enabled"},
    {"fill_pulse_min_opacity", "fill_enabled"},
    {"fill_pulse_min_opacity", "fill_pulse_enabled"},
    {"fill_pulse_max_opacity", "fill_enabled"},
    {"fill_pulse_max_opacity", "fill_pulse_enabled"},
};

inline constexpr int32_t kRequirementCount =
    static_cast<int32_t>(sizeof(kRequirements) / sizeof(kRequirements[0]));

// How many parents a row needs on: one for most, two for a pulse's own numbers, none for a row
// with no dependency. A caller uses it to say why a row is dim.
[[nodiscard]] inline int32_t parent_count(std::string_view key) {
    int32_t count = 0;
    for (const Requirement& requirement : kRequirements) {
        if (requirement.child == key) ++count;
    }
    return count;
}

// `on(parent_key)` answers whether a parent switch is on. A row is dim when it has at least one
// parent and one of them is off, which is the game's "all must be on".
template <typename IsOn>
[[nodiscard]] inline bool dimmed(std::string_view key, IsOn&& on) {
    bool has_parent = false;
    for (const Requirement& requirement : kRequirements) {
        if (requirement.child != key) continue;
        has_parent = true;
        if (!on(requirement.parent)) return true;
    }
    (void)has_parent;
    return false;
}

}  // namespace farlands::ui::dim

#endif  // FARLANDS_UI_SETTINGS_DIM_HPP
