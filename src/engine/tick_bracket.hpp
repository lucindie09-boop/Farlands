#ifndef FARLANDS_ENGINE_TICK_BRACKET_HPP
#define FARLANDS_ENGINE_TICK_BRACKET_HPP

// -----------------------------------------------------------------------------
// The physics tick's bracket: how long the sim's own step took, not how many ticks ran.
//
// The game's `debug_tick_marker.cpp` puts two markers at the ends of the physics callback order
// and reports the time between them, because a tick count says nothing about a tick that took
// 40 ms. V1 counts ticks (`src/client/player/vk_player.cpp`) and had no time inside them; this is the
// bracket as arithmetic: one sample a tick, a running total and a worst case, and a report every
// `kReportEvery` ticks.
//
// Engine-free and header-only, so a test can pin the average, the worst and the report cadence.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace VoxelEngine::tick_bracket {

// How many ticks one report covers: at 20 Hz that is ten seconds, long enough for a hitch to be
// visible and short enough that a run of a minute prints six lines.
inline constexpr int32_t kReportEvery = 200;

struct Bracket {
    int32_t ticks = 0;
    double total_ms = 0.0;
    double worst_ms = 0.0;

    // One tick's time. A negative or non-finite sample is a clock that went backwards, which is
    // not a tick: it is dropped rather than dragging the average down.
    void add(double ms) {
        if (!(ms >= 0.0)) return;
        ++ticks;
        total_ms += ms;
        if (ms > worst_ms) worst_ms = ms;
    }

    [[nodiscard]] double average_ms() const {
        return ticks > 0 ? total_ms / static_cast<double>(ticks) : 0.0;
    }

    // True when a report is due, and the bracket starts again. The caller prints; this only
    // decides when, so the report cannot drift from the count.
    [[nodiscard]] bool due() const { return ticks >= kReportEvery; }

    void reset() {
        ticks = 0;
        total_ms = 0.0;
        worst_ms = 0.0;
    }
};

}  // namespace VoxelEngine::tick_bracket

#endif  // FARLANDS_ENGINE_TICK_BRACKET_HPP
