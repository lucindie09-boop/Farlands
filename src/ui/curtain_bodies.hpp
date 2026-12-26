#ifndef FARLANDS_UI_CURTAIN_BODIES_HPP
#define FARLANDS_UI_CURTAIN_BODIES_HPP

// -----------------------------------------------------------------------------
// The screen-change curtain's pile: V1's own small 2D rigid-body rule.
//
// The game (`src/godot_bindings/ui_block_curtain_world.cpp`, `_measure.cpp`) drops the
// sheet into a Godot 2D physics world: rectangles with mass, spin and friction, walls
// with off-screen slack, bodies that freeze once they have stood still on something
// solid, and a coverage measurement that decides when the wall is up. This header is
// the same idea without the engine: the sheet's recipe, the integrator, a separating-
// axis contact solve against walls and neighbours, the still-and-support freeze, the
// coverage read, and the seal swell that closes the last hairlines before the lattice
// takes over.
//
// It keeps the game's numbers (`ui_block_curtain_internal.hpp`): the 4.4-times gravity,
// the entry-speed and spin spreads, the 0.86 collider, the 0.08/0.9 damping, the
// 8 px / 0.2 rad still test at 0.06 s, the 6 px crush limit, the 0.9 fill and 0.3 s
// top-still cover rule with its 4 s fuse, and the 2.4/s swell to 3.4 with the 2 s
// hold fuse. What it does not keep is Godot's solver order or its exact heap: contacts
// are resolved by position then velocity in two passes a substep, which is enough for
// a pile of black squares that only has to look like one.
// -----------------------------------------------------------------------------

#include "ui/curtain_math.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace farlands::ui::curtain {

// The sheet's own bounds: one row more than fills the screen plus room for a tall
// window, the same role `curtain_fall.hpp`'s kFallMaxRows played.
inline constexpr int32_t kBodyMaxRows = 40;
inline constexpr int32_t kBodyCapacity = kColumns * kBodyMaxRows;

// The game's physics constants, named as they were.
inline constexpr double kBodyGravity = 980.0 * 4.4;   // px/s^2, the 4.4-times scale
inline constexpr double kBodyEntrySpeedVary = 25.0;
inline constexpr double kBodySpinMin = 0.3;
inline constexpr double kBodySpinMax = 1.4;
inline constexpr double kBodyLinearDamp = 0.08;
inline constexpr double kBodyAngularDamp = 0.9;
inline constexpr double kBodyPhysScale = 0.86;   // the collider, a share of the cell
inline constexpr double kBodyDrawScale = 0.92;   // the drawn square during the fall
inline constexpr double kBodyRowGap = 1.95;      // a row's pitch, in cells
inline constexpr double kBodyColumnDrop = 1.6;   // a column's random extra height
inline constexpr double kBodySideways = 8.0;
inline constexpr double kBodyJitter = 0.18;      // of a cell, the sheet's own scatter
inline constexpr double kBodyMassVary = 0.1;     // mass in [0.9, 1.1]

inline constexpr double kStillRadius = 8.0;      // px of drift that resets the clock
inline constexpr double kStillAngle = 0.2;       // rad
inline constexpr double kStillTime = 0.06;       // s of stillness before a freeze
inline constexpr double kCrushLimit = 6.0;       // px of worst overlap allowed to freeze
inline constexpr double kCoverFill = 0.9;
inline constexpr double kTopStillTime = 0.3;
inline constexpr double kTopStillSlack = 0.25;
inline constexpr double kCoverFuse = 4.0;

inline constexpr double kSealRate = 2.4;         // draw_scale growth, a second
inline constexpr double kMaxScale = 3.4;
inline constexpr double kSealSample = 0.06;      // s between coverage reads
inline constexpr double kHoldFuse = 2.0;         // s before the swell is called sealed
inline constexpr int32_t kSealCells = 160;
inline constexpr int32_t kSealRows = 90;

// The substep: the game's own 300 Hz, so a landing block never moves far enough in one
// step to tunnel, and three contact passes a step so a pile's weight has somewhere to go.
inline constexpr double kBodyStep = 1.0 / 300.0;
// Positional correction leaves this much overlap alone: without the slop every resting
// contact is "fixed" every substep and the pile never quite settles.
inline constexpr double kBodySlop = 0.4;

struct BodyBlock {
    double x = 0.0;
    double y = 0.0;
    double vx = 0.0;
    double vy = 0.0;
    double angle = 0.0;
    double spin = 0.0;
    double mass = 1.0;
    bool frozen = false;
    // Stillness bookkeeping: the pose the clock runs from, and how long it has held.
    double ax = 0.0;
    double ay = 0.0;
    double aa = 0.0;
    double still = 0.0;
    // What the last solve saw: standing on the floor, a wall or a frozen block, and the
    // deepest overlap any neighbour still has with this one.
    bool support = false;
    double overlap = 0.0;
};

struct BodySim {
    BodyBlock blocks[kBodyCapacity];
    int32_t count = 0;
    double width = 0.0;
    double height = 0.0;
    double side = 0.0;         // the cell's side: the sheet's pitch and the cover's unit
    double half = 0.0;         // the collider's half-side
    double age = 0.0;
    // The cover measurement (`process_cover`'s): how much of the sheet is on screen and
    // whether the pile's top has stopped moving.
    double filled = 0.0;
    double top_y = 1.0e300;
    double top_settled = 0.0;
    bool covered = false;
    // The seal: the drawn square swells from kBodyDrawScale until the wall is exact.
    double draw_scale = kBodyDrawScale;
    double seal_clock = 0.0;
    double seal_timer = 0.0;
    bool sealed = false;
    // The hold's own clock, for the caller's kHoldTime/kSealedHold bookkeeping.
    double hold_clock = 0.0;
    double sealed_at = -1.0;
};

[[nodiscard]] inline double body_random(uint32_t& state) {
    state = state * 1664525u + 1013904223u;
    return static_cast<double>((state >> 8) & 0xFFFFFFu) / 16777216.0;
}

[[nodiscard]] inline double body_range(uint32_t& state, double lo, double hi) {
    return lo + (hi - lo) * body_random(state);
}

// The sheet, above the screen: twelve columns, odd ones half a row lower, each column
// dropped its own height, every block spun and jittered. All released at once -- the
// order they land in is the fall's answer, not a schedule's.
inline void build_bodies(BodySim& sim, double width, double height, uint32_t seed) {
    sim = BodySim{};
    sim.width = width;
    sim.height = height;
    sim.side = cell_side(width);
    if (sim.side <= 0.0 || height <= 0.0) return;
    sim.half = sim.side * kBodyPhysScale * 0.5;
    uint32_t state = seed != 0u ? seed : 1u;
    const int32_t rows =
        std::min(static_cast<int32_t>(std::ceil(height / sim.side)) + 1, kBodyMaxRows);
    double column_drop[kColumns]{};
    for (int32_t col = 0; col < kColumns; ++col) {
        column_drop[col] = body_range(state, 0.0, sim.side * kBodyColumnDrop);
    }
    const double row_gap = sim.side * kBodyRowGap;
    for (int32_t row = 0; row < rows; ++row) {
        for (int32_t col = 0; col < kColumns && sim.count < kBodyCapacity; ++col) {
            const double bond = (col % 2 == 1) ? row_gap * 0.5 : 0.0;
            BodyBlock& block = sim.blocks[sim.count++];
            block.x = (static_cast<double>(col) + 0.5) * sim.side +
                      body_range(state, -kBodySideways, kBodySideways);
            block.y = -sim.side * 0.5 - static_cast<double>(row) * row_gap - bond -
                      column_drop[col] +
                      body_range(state, -kBodyJitter, kBodyJitter) * sim.side;
            block.vx = body_range(state, -18.0, 18.0);
            block.vy = body_range(state, -kBodyEntrySpeedVary, kBodyEntrySpeedVary);
            const double spin = body_range(state, kBodySpinMin, kBodySpinMax);
            block.spin = body_random(state) < 0.5 ? spin : -spin;
            block.mass = 1.0 + body_range(state, -kBodyMassVary, kBodyMassVary);
            block.ax = block.x;
            block.ay = block.y;
            block.aa = block.angle;
        }
    }
}

namespace detail {

// The box's three walls, as static rectangles: a floor whose top is the viewport's
// bottom edge, and two sides with the game's off-screen slack so a rotated pile has
// room to spread without a seam to escape through.
struct Wall {
    double min_x;
    double min_y;
    double max_x;
    double max_y;
};

inline void body_walls(const BodySim& sim, Wall out[3]) {
    const double slack = sim.side * 0.3;
    const double wall = 600.0;
    const double half_h = sim.height;
    out[0] = {-slack - wall * 2.0, sim.height, sim.width + slack * 2.0 + wall * 4.0,
              sim.height + half_h * 2.0};
    out[1] = {-slack - wall, -half_h * 3.0, -slack, half_h * 3.0};
    out[2] = {sim.width + slack, -half_h * 3.0, sim.width + slack + wall, half_h * 3.0};
}

// Separating-axis overlap of two oriented boxes (centre, angle, half extents): returns
// the smallest penetration and its axis (pointing from a to b), or a negative overlap
// when they do not touch. The game's squares only ever meet each other or a wall.
inline double body_overlap(double ax, double ay, double aa, double ahx, double ahy,
                           double bx, double by, double ba, double bhx, double bhy,
                           double& nx, double& ny) {
    const double ca = std::cos(aa);
    const double sa = std::sin(aa);
    const double cb = std::cos(ba);
    const double sb = std::sin(ba);
    const double dx = bx - ax;
    const double dy = by - ay;
    double best = 1.0e300;
    double bnx = 0.0;
    double bny = 0.0;
    // The four candidate axes: each box's own right and down directions.
    const double axes[4][2] = {{ca, sa}, {-sa, ca}, {cb, sb}, {-sb, cb}};
    for (const auto& axis : axes) {
        const double ux = axis[0];
        const double uy = axis[1];
        const double ra = ahx * (std::abs(ux * ca + uy * sa)) + ahy * (std::abs(-ux * sa + uy * ca));
        const double rb = bhx * (std::abs(ux * cb + uy * sb)) + bhy * (std::abs(-ux * sb + uy * cb));
        const double dist = std::abs(dx * ux + dy * uy);
        const double overlap = ra + rb - dist;
        if (overlap < best) {
            best = overlap;
            const double sign = (dx * ux + dy * uy) >= 0.0 ? 1.0 : -1.0;
            bnx = ux * sign;
            bny = uy * sign;
        }
    }
    nx = bnx;
    ny = bny;
    return best;
}

} // namespace detail

// One substep of the pile: gravity and damping, then two passes of contacts against the
// walls and every other block close enough to touch. Positions are corrected first and
// the velocities answered from them, so a landing block does not sink and a resting
// pile does not jitter -- restitution is zero and friction takes most of the slide.
inline void step_bodies_substep(BodySim& sim, double h) {
    const int32_t n = sim.count;
    if (n <= 0 || h <= 0.0) return;
    for (int32_t i = 0; i < n; ++i) {
        BodyBlock& b = sim.blocks[i];
        b.support = false;
        b.overlap = 0.0;
        if (b.frozen) continue;
        b.vy += kBodyGravity * h;
        const double lin = std::exp(-kBodyLinearDamp * h);
        const double ang = std::exp(-kBodyAngularDamp * h);
        b.vx *= lin;
        b.vy *= lin;
        b.spin *= ang;
        b.x += b.vx * h;
        b.y += b.vy * h;
        b.angle += b.spin * h;
    }

    detail::Wall walls[3];
    detail::body_walls(sim, walls);
    const double reach = sim.side;  // centres further apart than this cannot touch

    for (int32_t pass = 0; pass < 3; ++pass) {
        // Walls first: they are the floor the pile stands on.
        for (int32_t i = 0; i < n; ++i) {
            BodyBlock& b = sim.blocks[i];
            if (b.frozen) continue;
            for (const detail::Wall& wall : walls) {
                const double wx = (wall.min_x + wall.max_x) * 0.5;
                const double wy = (wall.min_y + wall.max_y) * 0.5;
                const double whx = (wall.max_x - wall.min_x) * 0.5;
                const double why = (wall.max_y - wall.min_y) * 0.5;
                double nx = 0.0;
                double ny = 0.0;
                const double overlap = detail::body_overlap(
                    b.x, b.y, b.angle, sim.half, sim.half, wx, wy, 0.0, whx, why, nx, ny);
                if (overlap <= 0.0) continue;
                const double push = std::max(overlap - kBodySlop, 0.0);
                b.x -= nx * push;
                b.y -= ny * push;
                b.support = true;
                // Kill the approach and most of the slide: the game's friction is 0.98.
                const double vn = b.vx * nx + b.vy * ny;
                if (vn > 0.0) {
                    b.vx -= nx * vn;
                    b.vy -= ny * vn;
                }
                const double tx = -ny;
                const double ty = nx;
                const double vt = b.vx * tx + b.vy * ty;
                b.vx -= tx * vt * 0.98;
                b.vy -= ty * vt * 0.98;
            }
        }
        // Blocks against blocks.
        for (int32_t i = 0; i < n; ++i) {
            BodyBlock& a = sim.blocks[i];
            for (int32_t j = i + 1; j < n; ++j) {
                BodyBlock& b = sim.blocks[j];
                const double dx = b.x - a.x;
                if (std::abs(dx) >= reach * 2.0) continue;
                const double dy = b.y - a.y;
                if (std::abs(dy) >= reach * 2.0) continue;
                double nx = 0.0;
                double ny = 0.0;
                const double overlap = detail::body_overlap(a.x, a.y, a.angle, sim.half,
                                                          sim.half, b.x, b.y, b.angle,
                                                          sim.half, sim.half, nx, ny);
                if (overlap <= 0.0) continue;
                const double wa = a.frozen ? 0.0 : 1.0 / a.mass;
                const double wb = b.frozen ? 0.0 : 1.0 / b.mass;
                const double wsum = wa + wb;
                if (wsum <= 0.0) continue;
                const double push = std::max(overlap - kBodySlop, 0.0) / wsum;
                if (!a.frozen) {
                    a.x -= nx * push * wa;
                    a.y -= ny * push * wa;
                }
                if (!b.frozen) {
                    b.x += nx * push * wb;
                    b.y += ny * push * wb;
                }
                // Support: a frozen block or the floor is what a still block stands on.
                if (b.frozen) a.support = true;
                if (a.frozen) b.support = true;
                const double depth = std::min(overlap, 1.0e9);
                if (!a.frozen) a.overlap = std::max(a.overlap, depth);
                if (!b.frozen) b.overlap = std::max(b.overlap, depth);
                // Velocity answer: separate the normal approach, bleed the slide.
                const double rvx = b.vx - a.vx;
                const double rvy = b.vy - a.vy;
                const double vn = rvx * nx + rvy * ny;
                if (vn < 0.0) {
                    const double jn = -vn / wsum;
                    if (!a.frozen) {
                        a.vx -= nx * jn * wa;
                        a.vy -= ny * jn * wa;
                    }
                    if (!b.frozen) {
                        b.vx += nx * jn * wb;
                        b.vy += ny * jn * wb;
                    }
                    const double tx = -ny;
                    const double ty = nx;
                    const double vt = rvx * tx + rvy * ty;
                    const double jt = std::clamp(-vt * 0.98 / wsum, -std::abs(jn) * 0.98,
                                                 std::abs(jn) * 0.98);
                    if (!a.frozen) {
                        a.vx -= tx * jt * wa;
                        a.vy -= ty * jt * wa;
                    }
                    if (!b.frozen) {
                        b.vx += tx * jt * wb;
                        b.vy += ty * jt * wb;
                    }
                }
            }
        }
    }
}

// One frame of the drop: fixed substeps, then the still-and-support freeze and the
// coverage measurement, once per frame like the game's process_cover.
inline void step_bodies(BodySim& sim, double dt) {
    if (sim.count <= 0 || dt <= 0.0) return;
    sim.age += dt;
    double remaining = dt;
    while (remaining > 0.0) {
        const double h = std::min(kBodyStep, remaining);
        step_bodies_substep(sim, h);
        remaining -= h;
    }
    for (int32_t i = 0; i < sim.count; ++i) {
        BodyBlock& b = sim.blocks[i];
        if (b.frozen) continue;
        const double dx = b.x - b.ax;
        const double dy = b.y - b.ay;
        double da = b.angle - b.aa;
        while (da > 3.141592653589793) da -= 6.283185307179586;
        while (da < -3.141592653589793) da += 6.283185307179586;
        if (dx * dx + dy * dy > kStillRadius * kStillRadius || std::abs(da) > kStillAngle) {
            b.ax = b.x;
            b.ay = b.y;
            b.aa = b.angle;
            b.still = 0.0;
            continue;
        }
        b.still += dt;
        if (b.still >= kStillTime && b.support && b.overlap <= kCrushLimit) {
            b.frozen = true;
            b.vx = 0.0;
            b.vy = 0.0;
            b.spin = 0.0;
        }
    }
    // The coverage read: a block is inside once it has reached the screen, and the top
    // is the highest one that has.
    int32_t inside = 0;
    double surface = 1.0e300;
    for (int32_t i = 0; i < sim.count; ++i) {
        const BodyBlock& b = sim.blocks[i];
        if (b.y + sim.side * 0.5 >= 0.0) {
            ++inside;
            surface = std::min(surface, b.y);
        }
    }
    sim.filled = static_cast<double>(inside) / static_cast<double>(sim.count);
    if (sim.filled < kCoverFill || surface >= 1.0e300) {
        sim.top_settled = 0.0;
    } else if (std::abs(surface - sim.top_y) <= sim.side * kTopStillSlack) {
        sim.top_settled += dt;
    } else {
        sim.top_y = surface;
        sim.top_settled = 0.0;
    }
    sim.covered =
        (sim.filled >= kCoverFill && sim.top_settled >= kTopStillTime) || sim.age >= kCoverFuse;
}

// Every unfrozen block frozen where it stands: what the game does the moment the cover
// is declared, so the hold's swell works on a still pile.
inline void freeze_bodies(BodySim& sim) {
    for (int32_t i = 0; i < sim.count; ++i) {
        BodyBlock& b = sim.blocks[i];
        b.frozen = true;
        b.vx = 0.0;
        b.vy = 0.0;
        b.spin = 0.0;
    }
}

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

#endif // FARLANDS_UI_CURTAIN_BODIES_HPP
