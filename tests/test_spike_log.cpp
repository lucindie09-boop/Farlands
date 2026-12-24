// The spike logger's rule: the threshold against the running median, the line it writes, the
// summary it shows, and the ring the file is built from. Plain numbers, no window and no file.

#include "doctest.h"

#include "ui/spike_log.hpp"

#include <string>

namespace spike = farlands::ui::spike_log;

TEST_CASE("a spike is 1.6x the median and at least a millisecond over it") {
    // A median of 10 ms: the ratio alone would take 16.0, the floor alone would take 11.0, and
    // the frame has to clear both.
    CHECK_FALSE(spike::is_spike(16.0, 10.0));
    CHECK(spike::is_spike(16.01, 10.0));
    CHECK_FALSE(spike::is_spike(10.9, 10.0));
    // The floor alone is not enough: 11.0 ms is over the median by a millisecond but nowhere near
    // 1.6 times it, and the rule asks for both.
    CHECK_FALSE(spike::is_spike(11.0, 10.0));
    // A fast machine: 0.3 ms frames need 1.3 ms to count, not 0.48.
    CHECK_FALSE(spike::is_spike(0.6, 0.3));
    CHECK(spike::is_spike(1.3, 0.3));
    // Nothing to compare against yet.
    CHECK_FALSE(spike::is_spike(100.0, 0.0));
    CHECK_FALSE(spike::is_spike(100.0, -1.0));
}

TEST_CASE("the median is the middle of the window, upper middle on an even count") {
    float times[spike::kWindow]{};
    CHECK(spike::median_of(times, 0) == 0.0);
    times[0] = 10.0f;
    CHECK(spike::median_of(times, 1) == 10.0);
    times[1] = 20.0f;
    // Two samples: the upper middle, which is the game's `sorted[size / 2]`.
    CHECK(spike::median_of(times, 2) == 20.0);
    times[2] = 5.0f;
    CHECK(spike::median_of(times, 3) == 10.0);
    // The window is a bound: a count past it reads the first `kWindow` samples only, and the rest
    // of this array is zero, so the middle of 180 sorted values is 0.
    CHECK(spike::median_of(times, spike::kWindow + 50) == 0.0);
}

TEST_CASE("the median waits for thirty samples and moves every fifteenth frame") {
    spike::Log log;
    spike::reset(log, 0.0);
    std::string line;
    // Twenty-nine frames of 10 ms: no median yet, so nothing spikes even at 100 ms.
    for (int32_t i = 0; i < 29; ++i) {
        CHECK_FALSE(spike::note(log, 10.0, 0.01 * i, {}, line));
    }
    CHECK(log.median == 0.0);
    // The thirtieth frame is a multiple of fifteen, so the median lands: 10 ms.
    CHECK_FALSE(spike::note(log, 10.0, 0.29, {}, line));
    CHECK(log.median == 10.0);
    // A 20 ms frame is a spike now, and the line says so.
    CHECK(spike::note(log, 20.0, 0.30, spike::Extras{8, 3}, line));
    CHECK(log.spikes == 1);
    CHECK(log.gap_count == 0);  // the first spike has no gap
}

TEST_CASE("a spike's line is the game's own shape") {
    spike::Spike spike;
    spike.t = 12.5;
    spike.gap = -1.0;
    spike.ms = 33.34;
    spike.median = 16.67;
    spike.extras = spike::Extras{8, 3};
    CHECK(spike::format_line(spike) ==
          "t=12.50 gap=-1.00 frame=33.34ms (median 16.67) bodies=8 awake=3");
    spike.gap = 2.25;
    spike.extras = spike::Extras{0, 0};
    CHECK(spike::format_line(spike) ==
          "t=12.50 gap=2.25 frame=33.34ms (median 16.67) bodies=0 awake=0");
}

TEST_CASE("the summary is the count and the gaps' three numbers") {
    spike::Log log;
    spike::reset(log, 0.0);
    CHECK(spike::format_summary(log, "userdata/spikes.log") ==
          "0 spike(s), too few for a pattern. Log: userdata/spikes.log");
    log.spikes = 3;
    log.gaps[0] = 4.0;
    log.gaps[1] = 1.0;
    log.gaps[2] = 2.0;
    log.gap_count = 3;
    CHECK(spike::format_summary(log, "userdata/spikes.log") ==
          "3 spikes; gap min 1.00 / median 2.00 / max 4.00 s. Log: userdata/spikes.log");
    // A null path falls back to the game's own.
    CHECK(spike::format_summary(log, nullptr) ==
          "3 spikes; gap min 1.00 / median 2.00 / max 4.00 s. Log: user://spikes.log");
}

TEST_CASE("the second spike carries the gap since the first") {
    spike::Log log;
    spike::reset(log, 100.0);
    std::string line;
    for (int32_t i = 0; i < 30; ++i) {
        spike::note(log, 10.0, 100.0 + 0.01 * i, {}, line);
    }
    CHECK(spike::note(log, 40.0, 101.0, {}, line));
    CHECK(line.find("t=1.00 gap=-1.00") == 0);
    CHECK(spike::note(log, 40.0, 103.5, {}, line));
    CHECK(line.find("t=3.50 gap=2.50") == 0);
    CHECK(log.spikes == 2);
    CHECK(log.gap_count == 1);
    CHECK(log.gaps[0] == 2.5);
}

TEST_CASE("the ring keeps the newest lines and hands them back oldest first") {
    spike::Log log;
    spike::reset(log, 0.0);
    std::string line;
    for (int32_t i = 0; i < 30; ++i) {
        spike::note(log, 10.0, 0.01 * i, {}, line);
    }
    // More spikes than the ring holds. The median is held at 10 ms, because a running median
    // would climb into the spikes themselves and stop calling them spikes -- which is the rule
    // working, not the ring failing.
    const int32_t wanted = spike::kMaxLines + 5;
    for (int32_t i = 0; i < wanted; ++i) {
        // The frame counter is held off the median's cadence too, so the window cannot climb into
        // the spikes and stop calling them spikes.
        log.frame = 0;
        log.median = 10.0;
        CHECK(spike::note(log, 40.0, 1.0 + 0.1 * i, {}, line));
    }
    CHECK(log.spikes == wanted);
    CHECK(log.line_count == spike::kMaxLines);
    // The oldest five are gone; the first line kept is the sixth spike's.
    const std::string first(spike::line_at(log, 0));
    CHECK(first.find("t=1.50") == 0);
    const std::string last(spike::line_at(log, spike::kMaxLines - 1));
    CHECK(last.find("t=") == 0);
    CHECK(spike::line_at(log, -1)[0] == '\0');
    CHECK(spike::line_at(log, spike::kMaxLines)[0] == '\0');
}

TEST_CASE("a reset starts the log over") {
    spike::Log log;
    spike::reset(log, 5.0);
    std::string line;
    for (int32_t i = 0; i < 30; ++i) {
        spike::note(log, 10.0, 5.0 + 0.01 * i, {}, line);
    }
    CHECK(spike::note(log, 40.0, 6.0, {}, line));
    CHECK(log.spikes == 1);
    spike::reset(log, 20.0);
    CHECK(log.spikes == 0);
    CHECK(log.samples == 0);
    CHECK(log.line_count == 0);
    CHECK(log.median == 0.0);
    CHECK(log.start == 20.0);
}
