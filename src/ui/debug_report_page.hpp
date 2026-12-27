#ifndef FARLANDS_UI_DEBUG_REPORT_PAGE_HPP
#define FARLANDS_UI_DEBUG_REPORT_PAGE_HPP

// -----------------------------------------------------------------------------
// The P page: the client's own performance report, in columns.
//
// The client's page (`src/client/app/vk_scene_report.cpp`, `src/client/app/vk_hud_debug.cpp`)
// prints the device's own counters and the streamer's timings --
// frame and GPU time, draw calls, surfaces, chunks, the fill and mesh phases, and the lock
// telemetry -- one row a line, in the same `Label: value` shape as F3. The page's shape is
// what this header pins, so the screens read the same way.
//
// Three rows are process monitors, read from `src/debug/system_stats.hpp` (both
// platform halves are in the link): `Proc` is this process's share of the CPU, `Mem` its working
// set. A negative reading is one the run does not have, and it prints as a dash.
//
// `Objs` is the objects the frame drew; `Locks` is every shard wait of the
// session and the longest one, from `core/shard_lock.hpp`'s non-draining tally.
//
// Engine-free: no window, no device, no clock.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <cstdio>
#include <string>

namespace farlands::ui::debug_report {

inline constexpr int32_t kRowCount = 11;
// The GPU pass split under the fixed rows: one row a render pass the frame's
// timestamp queries named ("scene:opaque", "present", a post pass), capped so
// the column cannot outgrow the screen. `pass_count` is how many are filled.
inline constexpr int32_t kMaxPassRows = 8;

[[nodiscard]] inline const char* row_label(int32_t row) {
    static constexpr const char* kLabels[kRowCount] = {
        "Frame", "GPU", "Draws", "Surfaces", "Chunks", "Fill", "Mesh", "Objs", "Proc", "Mem",
        "Locks"};
    return row >= 0 && row < kRowCount ? kLabels[row] : "";
}

// The page's readings. Every negative number is a reading the run does not have and prints as a
// dash rather than as a zero the run never measured.
struct Readings {
    double frame_ms = 0.0;
    double gpu_ms = 0.0;
    int32_t draws = 0;
    int32_t surfaces = 0;
    int32_t chunks = 0;
    double fill_ms = -1.0;
    double mesh_ms = -1.0;
    // What the frame drew: one count for every drawable the device recorded.
    int32_t objects = -1;
    // This process's share of the CPU, 0..100, and its working set in MB.
    double proc_percent = -1.0;
    double mem_mb = -1.0;
    // Every contended shard acquisition of the session, and the longest wait in microseconds.
    uint64_t lock_waits = 0;
    double lock_worst_us = 0.0;
    // False until something has measured a lock: a run with no contention still held shards, but a
    // page that printed "0 waits" before the first frame would be claiming a measurement.
    bool locks_measured = false;
    // The frame's GPU time split into its render passes, in recording order.
    int32_t pass_count = 0;
    std::string pass_names[kMaxPassRows];
    double pass_ms[kMaxPassRows] = {};
};

// One pass row's label: the pass's own name ("scene", "present", "blur@2"), empty
// past `pass_count` so the column ends where the measurements do.
[[nodiscard]] inline const char* pass_label(int32_t row, const Readings& readings) {
    return row >= 0 && row < readings.pass_count && row < kMaxPassRows
               ? readings.pass_names[row].c_str()
               : "";
}

[[nodiscard]] inline std::string pass_value(int32_t row, const Readings& readings) {
    if (pass_label(row, readings)[0] == '\0') {
        return std::string();
    }
    char buffer[32] = {};
    std::snprintf(buffer, sizeof buffer, "%.2f ms", readings.pass_ms[row]);
    return std::string(buffer);
}

[[nodiscard]] inline std::string row_value(int32_t row, const Readings& readings) {
    char buffer[64] = {};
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
        case 5:
            if (readings.fill_ms < 0.0) return std::string();
            std::snprintf(buffer, sizeof buffer, "%.0f ms", readings.fill_ms);
            return std::string(buffer);
        case 6:
            if (readings.mesh_ms < 0.0) return std::string();
            std::snprintf(buffer, sizeof buffer, "%.0f ms", readings.mesh_ms);
            return std::string(buffer);
        case 7:
            return readings.objects < 0 ? std::string() : std::to_string(readings.objects);
        case 8:
            if (readings.proc_percent < 0.0) return std::string();
            std::snprintf(buffer, sizeof buffer, "%.0f %%", readings.proc_percent);
            return std::string(buffer);
        case 9:
            if (readings.mem_mb < 0.0) return std::string();
            std::snprintf(buffer, sizeof buffer, "%.0f MB", readings.mem_mb);
            return std::string(buffer);
        case 10: {
            if (!readings.locks_measured) return std::string();
            std::snprintf(buffer, sizeof buffer, "%llu waits, %.0f us worst",
                          static_cast<unsigned long long>(readings.lock_waits),
                          readings.lock_worst_us);
            return std::string(buffer);
        }
        default: return std::string();
    }
}

}  // namespace farlands::ui::debug_report

#endif  // FARLANDS_UI_DEBUG_REPORT_PAGE_HPP
