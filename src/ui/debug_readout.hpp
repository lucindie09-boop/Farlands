#pragma once

// Two of the debug screen's conversions, without the screen: a day fraction as a
// minute of the day, and a percentage as the whole number its row prints.
//
// They were inline in src/godot_bindings/debug_screen_readings.cpp, where the
// rounding edges -- the last second of a day is midnight, not 24:00, and a
// negative percentage means "no counter", not "idle" -- were untestable because
// the screen needs a window and a frame. The text stays in the node, so the
// rows print exactly the strings they printed before.

#include <cmath>
#include <cstdint>

namespace farlands::ui::debug_readout {

// `day_time` is a fraction of the day (0 midnight, 0.5 noon). The nearest minute,
// wrapped: 0.99999 is 00:00, not 24:00, because a day's last second rounds into
// the next day. A non-finite reading answers -1, which the caller prints as "-"
// rather than as a time.
[[nodiscard]] inline int32_t minutes_of_day(double day_time) {
    if (!std::isfinite(day_time)) return -1;
    double wrapped = std::fmod(day_time, 1.0);
    if (wrapped < 0.0) wrapped += 1.0;
    return static_cast<int32_t>(std::llround(wrapped * 1440.0)) % 1440;
}

// A platform usage counter, rounded for its "%d%%" row. Negative stays negative:
// the readings use -1 for "this platform has no counter", and the caller prints
// that as "-".
[[nodiscard]] inline int32_t percent_whole(double percent) {
    return static_cast<int32_t>(std::llround(percent));
}

} // namespace farlands::ui::debug_readout
