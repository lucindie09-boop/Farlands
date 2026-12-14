// The navigation trace: the breadcrumb the frame walk keeps and the line the summary prints.
// See vk_nav_trace.hpp for what it is and what it deliberately cannot say.

#include "tools/vk/vk_nav_trace.hpp"

#include "tools/vk/vk_ghost.hpp"
#include "tools/vk/vk_mobs.hpp"
#include "tools/vk/vk_overlay.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

namespace vk1 {
namespace detail {
namespace nav_trace {

namespace {

// Amber: the paste ghost is cyan, a hitbox is red and the chunk lattice is cold blue, so a fourth
// trace colour has to be one no mark above takes.
constexpr float kTrailColour[3] = {1.0f, 0.72f, 0.25f};

struct Cell {
    int32_t x = 0;
    int32_t y = 0;
    int32_t z = 0;

    [[nodiscard]] bool operator==(const Cell& other) const noexcept {
        return x == other.x && y == other.y && z == other.z;
    }
};

// One body's own state: the cell it stood in when last looked at, when it arrived there, and the
// cells it has left behind. `arrived` is a clock, not a counter: a run that stalls for a third of
// a second should read as stalled.
struct Body {
    bool seen = false;
    Cell at{};
    std::chrono::steady_clock::time_point arrived{};
    std::vector<Cell> trail;
};

// A body's state is its spawn order, which is the order `Mobs::body_feet` and the summary both
// walk. A body that dies moves the indices down, so the trail of the last body can be picked up
// by a new one for a frame; that is a debug line's cost, not the world's.
std::vector<Body>& bodies() {
    static std::vector<Body> state;
    return state;
}

[[nodiscard]] Cell cell_of(const farlands::Vec3& at) {
    return Cell{static_cast<int32_t>(std::floor(at.x)), static_cast<int32_t>(std::floor(at.y)),
                static_cast<int32_t>(std::floor(at.z))};
}

} // namespace

void frame(const Mobs& mobs) {
    std::vector<Body>& state = bodies();
    const int32_t alive = mobs.alive_count();
    const int32_t counted = alive < kBodyMax ? alive : kBodyMax;
    const auto now = std::chrono::steady_clock::now();
    state.resize(static_cast<size_t>(counted));
    for (int32_t i = 0; i < counted; ++i) {
        Body& body = state[static_cast<size_t>(i)];
        const Cell here = cell_of(mobs.body_feet(i));
        if (!body.seen) {
            body.seen = true;
            body.at = here;
            body.arrived = now;
            body.trail.clear();
            body.trail.push_back(here);
            continue;
        }
        if (body.at == here) continue;
        // A new cell: the body moved, so the rise it was pressed at is behind it and the clock
        // starts again from this cell.
        body.at = here;
        body.arrived = now;
        if (body.trail.size() >= static_cast<size_t>(kTrailMax)) {
            body.trail.erase(body.trail.begin());
        }
        body.trail.push_back(here);
    }
}

void overlay(Overlay& out) {
    // Newest cells first, so a trail longer than the cap loses its tail rather than its head: the
    // cells near the body are the ones a reader is asking about.
    int32_t drawn = 0;
    for (const Body& body : bodies()) {
        for (size_t i = body.trail.size(); i > 0 && drawn < kTrailMax; --i) {
            const Cell& cell = body.trail[i - 1];
            draw_cell_ghost(out, cell.x, cell.y, cell.z, cell.x, cell.y, cell.z, kTrailColour);
            ++drawn;
        }
        if (drawn >= kTrailMax) break;
    }
}

void report(int32_t index, const char* name, const char* mode, int32_t cells_left, bool has_head,
            const farlands::Vec3& head, int32_t replans, const char* reason) {
    const std::vector<Body>& state = bodies();
    double still = 0.0;
    Cell at{};
    bool seen = false;
    if (index >= 0 && static_cast<size_t>(index) < state.size()) {
        const Body& body = state[static_cast<size_t>(index)];
        seen = body.seen;
        at = body.at;
        if (seen) {
            const auto now = std::chrono::steady_clock::now();
            still = std::chrono::duration<double>(now - body.arrived).count();
        }
    }
    const Cell head_cell = has_head ? cell_of(head) : Cell{};
    // The re-plan tally: the count always, the reason word only when one was set, so a body whose
    // route never changed reads the same as before plus `replans 0`.
    char tally[128];
    if (reason != nullptr && reason[0] != '\0') {
        std::snprintf(tally, sizeof(tally), ", replans %d (%s)", replans, reason);
    } else {
        std::snprintf(tally, sizeof(tally), ", replans %d", replans);
    }
    std::printf("[v1] nav trace: %s mode '%s', %d cells left, head %d,%d,%d, still %.1f s in "
                "%d,%d,%d%s%s\n",
                name != nullptr ? name : "body", mode != nullptr ? mode : "idle", cells_left,
                head_cell.x, head_cell.y, head_cell.z, still, at.x, at.y, at.z, tally,
                seen ? "" : " (no breadcrumb: the frame walk never saw this body)");
    std::fflush(stdout);
}

} // namespace nav_trace
} // namespace detail
} // namespace vk1
