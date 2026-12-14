#ifndef FARLANDS_UI_CURTAIN_FALL_HPP
#define FARLANDS_UI_CURTAIN_FALL_HPP

// -----------------------------------------------------------------------------
// The screen-change curtain's falling pile: V1's own 2D rule.
//
// The game (`src/godot_bindings/ui_block_curtain_world.cpp`, `_measure.cpp`) drops a sheet of
// black squares into a box with Godot's 2D rigid bodies: it piles up, freezes, swells to seal
// the screen, and the lattice then falls away a row at a time. V1 has no 2D physics world, so
// this header is a small rule of its own: squares of one column fall straight down, land on
// the floor or on the top of a settled square below them, and stop. It is NOT Godot's solver
// and does not claim its bytes or the exact shape of its heap.
//
// Kept from the game's numbers (`ui_block_curtain_internal.hpp`): twelve columns across, one
// row more than fits, odd columns half a row lower, a little column drop and jitter, the entry
// speed spread, the 4.4-times gravity, a collider smaller than the drawn square, and the
// measurement -- covered when 90% of the squares are inside the screen and the top has been
// still for 0.3 s, or the cover fuse is up.
//
// Left out: rotation (V1's `UiRenderer::add_rect` has no angle, so a square falls upright) and
// the block-on-block pressure of the pile; a square rests on the column under it, so a pile is
// twelve stacks rather than one slumped heap.
// -----------------------------------------------------------------------------

#include "ui/curtain_math.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace farlands::ui::curtain {

// One block a column, plus the game's one extra row (`kExtraRows`), with room for a tall
// window: 32 rows of 12 squares is 384, which covers a 720-pixel-tall window down to a cell
// of 23 pixels. A narrower one keeps those rows and relies on the cover fuse.
inline constexpr int32_t kFallMaxRows = 32;
inline constexpr int32_t kFallCapacity = kColumns * kFallMaxRows;

// The game's gravity is 4.4 times Godot's default 2D gravity of 980 pixels a second squared.
inline constexpr double kFallGravityScale = 4.4;
inline constexpr double kFallProjectGravity = 980.0;
inline constexpr double kFallGravity = kFallProjectGravity * kFallGravityScale;
inline constexpr double kFallEntrySpeedVary = 25.0;
// A row's pitch is wider than the square it draws (the game's `row_gap`), and a column starts
// a random extra distance up (`column_drop`); neither is a schedule -- all blocks start at
// once and the fall decides the order.
inline constexpr double kFallRowGap = 1.95;
inline constexpr double kFallColumnDrop = 1.6;
inline constexpr double kFallSideways = 8.0;
inline constexpr double kFallJitter = 0.05;
inline constexpr double kFallExtraRows = 1.0;
// The collider is this share of the drawn square (the game's `kPhysScale`).
inline constexpr double kFallPhysScale = 0.86;
// The pile's top counts as still when it moves less than this share of a square.
inline constexpr double kFallTopStillTime = 0.3;
inline constexpr double kFallTopStillSlack = 0.25;
inline constexpr double kFallFill = 0.9;
inline constexpr double kFallFuse = 4.0;
// The sentinel a fresh pile's top holds so its first measurement is always a change.
inline constexpr double kFallNoTop = 1.0e300;

// One square: where its centre is, how fast it falls, and whether it has landed.
struct FallBlock {
    double x = 0.0;
    double y = 0.0;
    double vy = 0.0;
    bool resting = false;
};

// The whole drop: the squares, the viewport they fall in, and what the pile measures.
struct FallSim {
    FallBlock blocks[kFallCapacity];
    int32_t count = 0;
    double width = 0.0;
    double height = 0.0;
    double side = 0.0;
    double age = 0.0;
    double filled = 0.0;
    double top_y = kFallNoTop;
    double top_settled = 0.0;
    bool covered = false;
};

// A small deterministic generator: the same seed builds the same sheet, which is what lets a
// run's picture be compared with the next one.
[[nodiscard]] inline double fall_random(uint32_t& state) {
    state = state * 1664525u + 1013904223u;
    return static_cast<double>((state >> 8) & 0xFFFFFFu) / 16777216.0;
}

[[nodiscard]] inline double fall_range(uint32_t& state, double lo, double hi) {
    return lo + (hi - lo) * fall_random(state);
}

// The sheet, above the screen: one square a cell in twelve columns, the odd columns half a row
// lower, each column dropped its own random height. Nothing here restarts a previous drop.
inline void build_fall(FallSim& sim, double width, double height, uint32_t seed) {
    sim = FallSim{};
    sim.width = width;
    sim.height = height;
    sim.side = cell_side(width);
    if (sim.side <= 0.0 || height <= 0.0) return;
    uint32_t state = seed != 0u ? seed : 1u;
    const int32_t rows = std::min(row_count(width, height) + static_cast<int32_t>(kFallExtraRows),
                                  kFallMaxRows);
    double column_drop[kColumns]{};
    for (int32_t col = 0; col < kColumns; ++col) {
        column_drop[col] = fall_range(state, 0.0, sim.side * kFallColumnDrop);
    }
    for (int32_t row = 0; row < rows; ++row) {
        for (int32_t col = 0; col < kColumns && sim.count < kFallCapacity; ++col) {
            const double bond = (col % 2 == 1) ? sim.side * kFallRowGap * 0.5 : 0.0;
            FallBlock& block = sim.blocks[sim.count++];
            block.x = (static_cast<double>(col) + 0.5) * sim.side +
                      fall_range(state, -kFallSideways, kFallSideways);
            block.y = -sim.side * 0.5 - static_cast<double>(row) * sim.side * kFallRowGap - bond -
                      column_drop[col] +
                      fall_range(state, -kFallJitter, kFallJitter) * sim.side;
            block.vy = fall_range(state, -kFallEntrySpeedVary, kFallEntrySpeedVary);
        }
    }
}

// One step of the drop. A square falls under the game's gravity and lands when its bottom
// reaches the floor or the top of a settled square whose centre is within half a cell of its
// own -- the column it belongs to. Landing snaps it onto that top, so no square sinks in.
inline void step_fall(FallSim& sim, double dt) {
    if (sim.count <= 0 || sim.side <= 0.0 || dt <= 0.0) return;
    sim.age += dt;
    const double phys = sim.side * kFallPhysScale;
    const double half = phys * 0.5;
    const double reach = sim.side * 0.5;
    for (int32_t i = 0; i < sim.count; ++i) {
        FallBlock& block = sim.blocks[i];
        if (block.resting) continue;
        block.vy += kFallGravity * dt;
        block.y += block.vy * dt;
        double land_y = sim.height - half;
        for (int32_t j = 0; j < sim.count; ++j) {
            if (j == i) continue;
            const FallBlock& below = sim.blocks[j];
            if (!below.resting) continue;
            if (std::abs(below.x - block.x) >= reach) continue;
            land_y = std::min(land_y, below.y - phys);
        }
        if (block.y >= land_y) {
            block.y = land_y;
            block.vy = 0.0;
            block.resting = true;
        }
    }
    // The game's measurement (`ui_block_curtain_measure.cpp`): a square is inside once it has
    // reached the screen, and the top is the highest block that has.
    int32_t inside = 0;
    double surface = kFallNoTop;
    for (int32_t i = 0; i < sim.count; ++i) {
        const FallBlock& block = sim.blocks[i];
        if (block.y + sim.side * 0.5 >= 0.0) {
            ++inside;
            surface = std::min(surface, block.y);
        }
    }
    sim.filled = static_cast<double>(inside) / static_cast<double>(sim.count);
    if (surface >= kFallNoTop || sim.filled < kFallFill) {
        sim.top_settled = 0.0;
    } else if (std::abs(surface - sim.top_y) <= sim.side * kFallTopStillSlack) {
        sim.top_settled += dt;
    } else {
        sim.top_y = surface;
        sim.top_settled = 0.0;
    }
    sim.covered = (sim.filled >= kFallFill && sim.top_settled >= kFallTopStillTime) ||
                  sim.age >= kFallFuse;
}

}  // namespace farlands::ui::curtain

#endif  // FARLANDS_UI_CURTAIN_FALL_HPP
