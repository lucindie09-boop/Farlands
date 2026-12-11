#ifndef FARLANDS_UI_DEBUG_REPORT_PAGE_HPP
#define FARLANDS_UI_DEBUG_REPORT_PAGE_HPP

// -----------------------------------------------------------------------------
// The P page: the engine's own performance report, mirrored into columns.
//
// The game's page (`src/godot_bindings/debug_screen_report.cpp`) prints the engine's monitors --
// frame and GPU time, draw calls, surfaces, chunks, the fill and mesh phases, and the lock
// telemetry -- one row a line, in the same `Label: value` shape as F3. V1 has no engine to ask,
// so its numbers are the device's own counters and the streamer's timings; the page's shape is
// what this header pins, so the two screens read the same way.
//
// Engine-free: no window, no device, no clock.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <cstdio>
#include <string>

namespace farlands::ui::debug_report {

inline constexpr int32_t kRowCount = 8;

[[nodiscard]] inline const char* row_label(int32_t row) {
    static constexpr const char* kLabels[kRowCount] = {
        "Frame", "GPU", "Draws", "Surfaces", "Chunks", "Fill", "Mesh", "Locks"};
    return row >= 0 && row < kRowCount ? kLabels[row] : "";
}

// The page's readings. `locks` is the number of exclusive shard sections the run has held, which
// is the one engine monitor V1 can answer at all.
struct Readings {
    double frame_ms = 0.0;
    double gpu_ms = 0.0;
    int32_t draws = 0;
    int32_t surfaces = 0;
    int32_t chunks = 0;
    double fill_ms = 0.0;
    double mesh_ms = 0.0;
    int32_t locks = 0;
};

[[nodiscard]] inline std::string row_value(int32_t row, const Readings& readings) {
    char buffer[48] = {};
    switch (row) {
        case 0:
            std::snprintf(buffer, sizeof buffer, "%.2f ms", readings.frame_ms);
            return std::string(buffer);
        case 1:
            std::snprintf(buffer, sizeof buffer, "%.2f ms", readings.gpu_ms);
            return std::string(buffer);
        case 2: return std::to_string(readings.draws);
        case 3: return std::to_string(readings.surfaces);
        case 4: return std::to_string(readings.chunks);
        // A negative reading is one this run does not have, and prints as a dash rather than as
        // a zero the run never measured.
        case 5:
            if (readings.fill_ms < 0.0) return std::string();
            std::snprintf(buffer, sizeof buffer, "%.0f ms", readings.fill_ms);
            return std::string(buffer);
        case 6:
            if (readings.mesh_ms < 0.0) return std::string();
            std::snprintf(buffer, sizeof buffer, "%.0f ms", readings.mesh_ms);
            return std::string(buffer);
        case 7:
            return readings.locks < 0 ? std::string() : std::to_string(readings.locks);
        default: return std::string();
    }
}

}  // namespace farlands::ui::debug_report

#endif  // FARLANDS_UI_DEBUG_REPORT_PAGE_HPP
