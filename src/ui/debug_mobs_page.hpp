#ifndef FARLANDS_UI_DEBUG_MOBS_PAGE_HPP
#define FARLANDS_UI_DEBUG_MOBS_PAGE_HPP

// -----------------------------------------------------------------------------
// The F3 screen's mob page: the crowd's frame, its split, the torch gather, the sleep policy and
// one row a body.
//
// The game's page (`src/godot_bindings/debug_screen_mobs.cpp`) is a column of rows under the
// general ones: how many bodies there are, how many are awake, how many the sleep policy parked,
// how many carry a torch, how many route plans the frame drained and how far the nearest body is.
// The game then prints a line a body from the crowd's own inspection. This header is the page's
// shape -- the row order, the labels and the one-line format -- so a test can pin what a reader
// sees. The numbers are the caller's.
//
// The per-body rows are bounded by `kMaxBodyRows`: eight rows under the totals, which is the crowd
// the timed spawn can reach (four) with room to spare, and the page's text then ends well above the
// hotbar at every interface scale. A crowd past eight prints its totals and the first eight rows;
// nothing overflows the screen.
//
// Engine-free: no window, no crowd, no clock.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <cstdio>
#include <string>

namespace farlands::ui::debug_mobs {

inline constexpr int32_t kRowCount = 6;
inline constexpr int32_t kMaxBodyRows = 8;

// The rows, in the order the page prints them: the crowd first, then what it costs.
[[nodiscard]] inline const char* row_label(int32_t row) {
    static constexpr const char* kLabels[kRowCount] = {"Bodies", "Awake", "Asleep",
                                                       "Torches", "Routes", "Nearest"};
    return row >= 0 && row < kRowCount ? kLabels[row] : "";
}

// One body's row: what the crowd in hand knows without asking the body's own sim.
struct BodyRow {
    bool used = false;
    char name[12] = {};   // "goblin", "zombie"
    float distance = 0.0f;  // blocks to the player, the same measure as `nearest`
};

// What a run has to put in them. `nearest` is in blocks; a crowd with no bodies prints a dash.
struct Readings {
    int32_t bodies = 0;
    int32_t awake = 0;
    int32_t asleep = 0;
    int32_t torches = 0;
    int32_t routes = 0;
    float nearest = 0.0f;
    bool has_nearest = false;
    BodyRow rows[kMaxBodyRows];
    int32_t body_rows = 0;  // how many of `rows` are filled, at most kMaxBodyRows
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

// The body rows under the totals: "Body 1" ... "Body 8".
[[nodiscard]] inline std::string body_row_label(int32_t index) {
    return "Body " + std::to_string(index + 1);
}

// "goblin, 12.4 blocks" for a filled row, and the empty string for one the run did not fill.
[[nodiscard]] inline std::string body_row_value(int32_t index, const Readings& readings) {
    if (index < 0 || index >= kMaxBodyRows || index >= readings.body_rows) return std::string();
    const BodyRow& row = readings.rows[index];
    if (!row.used) return std::string();
    char buffer[48] = {};
    std::snprintf(buffer, sizeof buffer, "%s, %.1f blocks", row.name,
                  static_cast<double>(row.distance));
    return std::string(buffer);
}

}  // namespace farlands::ui::debug_mobs

#endif  // FARLANDS_UI_DEBUG_MOBS_PAGE_HPP
