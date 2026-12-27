#ifndef FARLANDS_UI_COMPASS_MATH_HPP
#define FARLANDS_UI_COMPASS_MATH_HPP

// -----------------------------------------------------------------------------
// The compass readout's rule, without a camera or a window.
//
// The client (`src/client/app/vk_hud_overlay.cpp`) reads the camera's forward vector, takes
// the bearing from north and rounds it to one of eight letters at a 45-degree step. The
// bearing is read ten times a second, but the four menus that hide it are asked every frame,
// because the crosshair reads the same four and the two readouts must go and come back on the
// same frame.
//
// This header is that arithmetic: the letters, the index, the poll gate and the gate that a
// menu raises. The drawing, the window clock and the camera are the caller's.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstdint>

namespace farlands::ui::compass {

// The eight letters, north first: the index is the bearing over 45 degrees.
inline constexpr int32_t kDirectionCount = 8;
inline constexpr const char* kLetters[kDirectionCount] = {"N",  "NE", "E",  "SE",
                                                          "S",  "SW", "W",  "NW"};

// The readout in GUI units: 10 units of text, 1.5 units of outline, 7 units down from the
// screen's top edge. Each is multiplied by the interface scale.
inline constexpr double kFontUnits = 10.0;
inline constexpr double kOutlineUnits = 1.5;
inline constexpr double kTopUnits = 7.0;
// The bearing is read ten times a second: fast enough that a turn reads as a turn, slow
// enough that the letter is not a blur.
inline constexpr double kPollInterval = 0.1;

// Python's `%` and the game's `wrap_index`: a negative bearing wraps forward, not back.
[[nodiscard]] inline int32_t wrap_index(int32_t value, int32_t size) {
    if (size <= 0) return 0;
    const int32_t wrapped = value % size;
    return wrapped < 0 ? wrapped + size : wrapped;
}

// The letter for a bearing in degrees: 0 = north (-Z), 90 = east (+X). The rounding is the
// game's, so 22.5 degrees is north-east and 22.4 is north.
[[nodiscard]] inline const char* letter_for_bearing(double degrees) {
    if (!(degrees == degrees)) return kLetters[0];  // NaN: a readout with no bearing is north
    const double steps = std::round(degrees / 45.0);
    const int32_t index = wrap_index(static_cast<int32_t>(steps), kDirectionCount);
    return kLetters[index];
}

// The letter for a camera's forward vector, on the ground plane. `forward.x` is east,
// `forward.z` is south (north is -Z), which is the game's own `atan2(forward.x, -forward.z)`.
[[nodiscard]] inline const char* letter_for_forward(double x, double z) {
    constexpr double kRadiansToDegrees = 57.29577951308232;
    return letter_for_bearing(std::atan2(x, -z) * kRadiansToDegrees);
}

// One step of the poll: true when the bearing is due, and the accumulator rolls over. An
// empty readout is filled at once by the caller -- coming back on screen must not show the
// last bearing for another tenth of a second.
[[nodiscard]] inline bool poll_due(double& since, double delta) {
    if (!(delta > 0.0)) return false;
    since += delta;
    if (since < kPollInterval) return false;
    since = 0.0;
    return true;
}

// The four screens that hide the readout: the chat, the pack, the settings and the crafting
// table. One answer rather than four checks in two places, so the crosshair and the compass
// cannot disagree.
[[nodiscard]] inline bool menus_block(bool chat_open, bool inventory_open, bool settings_open,
                                      bool table_open) {
    return chat_open || inventory_open || settings_open || table_open;
}

}  // namespace farlands::ui::compass

#endif  // FARLANDS_UI_COMPASS_MATH_HPP
