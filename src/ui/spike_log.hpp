#ifndef FARLANDS_UI_SPIKE_LOG_HPP
#define FARLANDS_UI_SPIKE_LOG_HPP

// -----------------------------------------------------------------------------
// The frame-spike logger's rule, without a window and without a file.
//
// The client (`src/client/app/vk_scene_report.cpp`, `src/client/ui/vk_chat_world.cpp`) turns
// `/spikes` on, and from then on a frame
// that takes more than 1.6 times the running median AND at least 1 ms more than it writes one
// line to `user://spikes.log`. The median is taken over the last 180 frames and recomputed every
// fifteenth frame from a sorted copy, because sorting 180 floats every frame would be the
// logger's own hitch. `/spikes off` writes a summary: how many spikes, and the gap between them
// as a minimum, a median and a maximum.
//
// This header is that arithmetic and those words: the threshold, the median window, the line's
// format, the summary's format and a fixed ring of the lines already written. The clock, the
// file and the frame loop are the caller's.
//
// What the client's line does not carry: process monitors and the
// crowd's per-phase microseconds. There is no `Performance` singleton and no per-phase profiling,
// so the line says what the client can measure -- the frame, the median, the gap and the crowd's own
// counts -- and the row says so.
// -----------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace farlands::ui::spike_log {

// Frames the running median is taken over: three seconds at 60, enough that one spike cannot
// move the median it is measured against.
inline constexpr int32_t kWindow = 180;
// A frame is a spike when it is this much over the median AND at least the extra below: a small
// absolute floor keeps a fast machine's 0.3 ms frames from filling the log.
inline constexpr double kRatio = 1.6;
inline constexpr double kMinExtraMs = 1.0;
// The median is recomputed every fifteenth frame from a sorted copy.
inline constexpr int32_t kMedianEvery = 15;
// ... and not before there are this many samples: a median of three frames is noise.
inline constexpr int32_t kMedianMinSamples = 30;
// The gaps between spikes, and the lines kept for the file. Both are bounds on a run that
// spikes for an hour, not a target.
inline constexpr int32_t kMaxGaps = 512;
inline constexpr int32_t kMaxLines = 256;
inline constexpr int32_t kLineChars = 160;
// The game's own path, through the platform's `user://` prefix.
inline constexpr const char* kPath = "user://spikes.log";

// What the client can add to a line: the crowd's own counts, which the game read off its crowd node.
struct Extras {
    int32_t bodies = 0;
    int32_t awake = 0;
};

// One spike, as the line prints it. `gap` is the seconds since the last spike, or -1 for the
// first one (the game's own sentinel).
struct Spike {
    double t = 0.0;
    double gap = -1.0;
    double ms = 0.0;
    double median = 0.0;
    Extras extras{};
};

// The logger's state: the median's window, the clock, the gaps and the lines.
struct Log {
    float times[kWindow]{};
    int32_t samples = 0;
    int32_t frame = 0;
    double median = 0.0;
    double start = 0.0;
    double last_spike = -1.0;
    int32_t spikes = 0;
    double gaps[kMaxGaps]{};
    int32_t gap_count = 0;
    char lines[kMaxLines][kLineChars]{};
    int32_t line_count = 0;
    int32_t line_next = 0;
    bool on = false;
};

// A fresh log for a run that starts at `start_seconds` on its own clock.
inline void reset(Log& log, double start_seconds) {
    log = Log{};
    log.start = start_seconds;
}

// The median of the window, from a sorted copy. Zero when there is nothing to take it from,
// which is what makes the first frames never spike.
[[nodiscard]] inline double median_of(const float* times, int32_t count) {
    if (times == nullptr || count <= 0) return 0.0;
    float sorted[kWindow]{};
    const int32_t n = count < kWindow ? count : kWindow;
    for (int32_t i = 0; i < n; ++i) sorted[i] = times[i];
    std::sort(sorted, sorted + n);
    return static_cast<double>(sorted[n / 2]);
}

// The threshold, as one answer: a median of zero means there is nothing to compare against yet.
[[nodiscard]] inline bool is_spike(double ms, double median) {
    if (!(median > 0.0)) return false;
    return ms > median * kRatio && ms - median >= kMinExtraMs;
}

// One line, in the game's own shape: the time since the log started, the gap, the frame and the
// median it was measured against, then the crowd.
[[nodiscard]] inline std::string format_line(const Spike& spike) {
    char buffer[kLineChars] = {};
    std::snprintf(buffer, sizeof buffer,
                  "t=%.2f gap=%.2f frame=%.2fms (median %.2f) bodies=%d awake=%d", spike.t,
                  spike.gap, spike.ms, spike.median, spike.extras.bodies, spike.extras.awake);
    return std::string(buffer);
}

// The summary `/spikes off` shows: the count and the gaps' own three numbers, or the sentence a
// run with too few spikes gets. `path` is the file's globalized name, which the caller knows.
[[nodiscard]] inline std::string format_summary(const Log& log, const char* path) {
    const char* where = path != nullptr ? path : kPath;
    char buffer[kLineChars] = {};
    if (log.gap_count <= 0) {
        std::snprintf(buffer, sizeof buffer, "%d spike(s), too few for a pattern. Log: %s",
                      log.spikes, where);
        return std::string(buffer);
    }
    double sorted[kMaxGaps]{};
    const int32_t n = log.gap_count < kMaxGaps ? log.gap_count : kMaxGaps;
    for (int32_t i = 0; i < n; ++i) sorted[i] = log.gaps[i];
    std::sort(sorted, sorted + n);
    std::snprintf(buffer, sizeof buffer,
                  "%d spikes; gap min %.2f / median %.2f / max %.2f s. Log: %s", log.spikes,
                  sorted[0], sorted[n / 2], sorted[n - 1], where);
    return std::string(buffer);
}

// One frame. `ms` is this frame's time, `seconds` the run's clock, `extras` the crowd's counts.
// Returns true when the frame was a spike; `out_line` then holds the line, which the caller
// writes. The median is updated on the game's own cadence, before the test, so the frame that
// triggers a recompute is measured against the new median.
inline bool note(Log& log, double ms, double seconds, const Extras& extras,
                 std::string& out_line) {
    ++log.frame;
    if (log.samples < kWindow) {
        log.times[log.samples++] = static_cast<float>(ms);
    } else {
        log.times[log.frame % kWindow] = static_cast<float>(ms);
    }
    if (log.frame % kMedianEvery == 0 && log.samples >= kMedianMinSamples) {
        log.median = median_of(log.times, log.samples);
    }
    if (!is_spike(ms, log.median)) return false;

    Spike spike;
    spike.t = seconds - log.start;
    spike.gap = log.last_spike >= 0.0 ? spike.t - log.last_spike : -1.0;
    spike.ms = ms;
    spike.median = log.median;
    spike.extras = extras;
    log.last_spike = spike.t;
    ++log.spikes;
    if (spike.gap >= 0.0 && log.gap_count < kMaxGaps) {
        log.gaps[log.gap_count++] = spike.gap;
    }
    out_line = format_line(spike);
    // The ring: the oldest line is overwritten once the file has more than it keeps.
    char* slot = log.lines[log.line_next];
    std::snprintf(slot, kLineChars, "%s", out_line.c_str());
    log.line_next = (log.line_next + 1) % kMaxLines;
    if (log.line_count < kMaxLines) ++log.line_count;
    return true;
}

// The lines the file holds, oldest first, one per call: the ring's own order rather than the
// order they were written in, which is what a reader of the file wants.
[[nodiscard]] inline const char* line_at(const Log& log, int32_t index) {
    if (index < 0 || index >= log.line_count) return "";
    const int32_t first = log.line_count < kMaxLines ? 0 : log.line_next;
    return log.lines[(first + index) % kMaxLines];
}

}  // namespace farlands::ui::spike_log

#endif  // FARLANDS_UI_SPIKE_LOG_HPP
