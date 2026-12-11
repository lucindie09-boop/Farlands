#ifndef FARLANDS_UI_DEBUG_MOBS_PAGE_HPP
#define FARLANDS_UI_DEBUG_MOBS_PAGE_HPP

// -----------------------------------------------------------------------------
// The F3 screen's mob page: the crowd's frame, its split, the torch gather and the sleep policy.
//
// The game's page (`src/godot_bindings/debug_screen_mobs.cpp`) is a column of rows under the
// general ones: how many bodies there are, how many are awake, how many the sleep policy parked,
// how many carry a torch, how many route plans the frame drained and how far the nearest body is.
// This header is the page's shape -- the row order, the labels and the one-line format -- so a
// test can pin what a reader sees. The numbers are the caller's.
//
// Engine-free: no window, no crowd, no clock.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <cstdio>
#include <string>

namespace farlands::ui::debug_mobs {

inline constexpr int32_t kRowCount = 6;

// The rows, in the order the page prints them: the crowd first, then what it costs.
[[nodiscard]] inline const char* row_label(int32_t row) {
    static constexpr const char* kLabels[kRowCount] = {"Bodies", "Awake", "Asleep",
                                                       "Torches", "Routes", "Nearest"};
    return row >= 0 && row < kRowCount ? kLabels[row] : "";
}

// What a run has to put in them. `nearest` is in blocks; a crowd with no bodies prints a dash.
struct Readings {
    int32_t bodies = 0;
    int32_t awake = 0;
    int32_t asleep = 0;
    int32_t torches = 0;
    int32_t routes = 0;
    float nearest = 0.0f;
    bool has_nearest = false;
};

// One row's value as the page prints it. A reading the run does not have is an empty string,
// which the panel's own formatter prints as a dash.
[[nodiscard]] inline std::string row_value(int32_t row, const Readings& readings) {
    switch (row) {
        case 0: return std::to_string(readings.bodies);
        case 1: return std::to_string(readings.awake);
        case 2: return std::to_string(readings.asleep);
        case 3: return std::to_string(readings.torches);
        case 4: return std::to_string(readings.routes);
        case 5: {
            if (!readings.has_nearest) return std::string();
            char buffer[32] = {};
            std::snprintf(buffer, sizeof buffer, "%.1f blocks",
                          static_cast<double>(readings.nearest));
            return std::string(buffer);
        }
        default: return std::string();
    }
}

}  // namespace farlands::ui::debug_mobs

#endif  // FARLANDS_UI_DEBUG_MOBS_PAGE_HPP
