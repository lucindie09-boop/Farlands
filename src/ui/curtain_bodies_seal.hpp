#ifndef FARLANDS_UI_CURTAIN_BODIES_SEAL_HPP
#define FARLANDS_UI_CURTAIN_BODIES_SEAL_HPP

// -----------------------------------------------------------------------------
// The curtain pile's seal: the cheap coverage read and the swell that closes the
// last hairlines before the lattice takes over. Split out of
// `curtain_bodies.hpp` (the 500-line cap); it needs only the types in
// `curtain_bodies_types.hpp`, which `curtain_bodies.hpp` includes for you.
// -----------------------------------------------------------------------------

#include "ui/curtain_bodies_types.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace farlands::ui::curtain {

// The seal's cheap coverage read: each square stamps the coarse cells its own rotated
// bounds reach, and the fraction painted is the wall's coverage. It never decides the
// swap on its own -- the lattice that takes over tiles exactly, so a hairline it missed
// is covered by construction anyway.
[[nodiscard]] inline double body_coverage(const BodySim& sim, int32_t columns,
                                          int32_t rows) {
    if (columns <= 0 || rows <= 0 || sim.count <= 0) return 0.0;
    const double half = sim.side * sim.draw_scale * 0.5;
    const double cell_w = sim.width / static_cast<double>(columns);
    const double cell_h = sim.height / static_cast<double>(rows);
    std::vector<uint8_t> grid(static_cast<size_t>(columns) * static_cast<size_t>(rows), 0);
    for (int32_t i = 0; i < sim.count; ++i) {
        const BodyBlock& b = sim.blocks[i];
        const double c = std::cos(b.angle);
        const double s = std::sin(b.angle);
        const double reach = half * (std::abs(c) + std::abs(s));
        const int x0 = std::max(static_cast<int>(std::floor((b.x - reach) / cell_w)), 0);
        const int x1 = std::min(static_cast<int>(std::ceil((b.x + reach) / cell_w)), columns);
        const int y0 = std::max(static_cast<int>(std::floor((b.y - reach) / cell_h)), 0);
        const int y1 = std::min(static_cast<int>(std::ceil((b.y + reach) / cell_h)), rows);
        for (int gy = y0; gy < y1; ++gy) {
            const double py = (static_cast<double>(gy) + 0.5) * cell_h - b.y;
            for (int gx = x0; gx < x1; ++gx) {
                const size_t index = static_cast<size_t>(gy) * columns + gx;
                if (grid[index] == 1) continue;
                const double px = (static_cast<double>(gx) + 0.5) * cell_w - b.x;
                if (std::abs(px * c + py * s) <= half && std::abs(py * c - px * s) <= half) {
                    grid[index] = 1;
                }
            }
        }
    }
    int32_t painted = 0;
    for (const uint8_t v : grid) painted += v;
    return static_cast<double>(painted) /
           (static_cast<double>(columns) * static_cast<double>(rows));
}

// One frame of the hold: the drawn squares swell until the coverage read says the wall
// is exact (or the swell hits its ceiling, or the fuse ends the wait). Returns true on
// the frame `sealed` flips, so the caller can swap the pile for the lattice once.
inline bool step_seal(BodySim& sim, double dt) {
    if (sim.sealed || sim.count <= 0) return false;
    sim.hold_clock += dt;
    sim.draw_scale = std::min(kMaxScale, sim.draw_scale + kSealRate * dt);
    sim.seal_timer += dt;
    if (sim.seal_timer >= kSealSample) {
        sim.seal_timer = 0.0;
        if (body_coverage(sim, kSealCells, kSealRows) >= 0.995 ||
            sim.draw_scale >= kMaxScale) {
            sim.sealed = true;
        }
    }
    if (!sim.sealed && sim.hold_clock >= kHoldFuse) {
        sim.sealed = true;
    }
    if (sim.sealed && sim.sealed_at < 0.0) {
        sim.sealed_at = sim.hold_clock;
        return true;
    }
    return false;
}

} // namespace farlands::ui::curtain

#endif // FARLANDS_UI_CURTAIN_BODIES_SEAL_HPP
