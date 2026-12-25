#ifndef FARLANDS_UI_CURTAIN_MATH_HPP
#define FARLANDS_UI_CURTAIN_MATH_HPP

// -----------------------------------------------------------------------------
// The screen-change curtain's lattice, without a physics world.
//
// The game (`src/godot_bindings/ui_block_curtain_*`) drops a sheet of black blocks on the
// screen, lets 2D physics pile them up, then seals the wall and drops a LATTICE that tiles the
// viewport exactly. The lattice is the half that can be arithmetic: twelve columns across,
// however many rows the screen needs, the bottom row leaving first, each square falling with
// a constant acceleration and its own drift and delay. That is what this header is.
//
// What it is not: the pile. The fall of the sheet is the engine's own rigid bodies, and V1 has
// no 2D physics, so V1 shows the lattice and not the pile. The row says so.
//
// Numbers are the Godot node's (`ui_block_curtain_internal.hpp`), named as they were.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstdint>

namespace farlands::ui::curtain {

inline constexpr int32_t kColumns = 12;
inline constexpr double kRevealAccel = 3800.0;      // pixels a second squared
inline constexpr double kRevealRowStagger = 0.045;  // seconds between two rows starting
inline constexpr double kRevealSpread = 0.06;       // the random extra a square waits
inline constexpr double kRevealDrift = 45.0;        // pixels a second, sideways
inline constexpr double kRevealSpin = 1.1;          // radians a second, the fall's turn
inline constexpr double kRevealGuard = 1.5;         // a reveal that will not finish ends here
inline constexpr double kBlastSpeed = 2900.0;
inline constexpr double kBlastDamp = 1.5;
inline constexpr double kBlastMargin = 8.0;
inline constexpr double kBlastVary = 0.28;          // the throw's speed spread, a share
inline constexpr double kBlastSpin = 7.0;           // radians a second, the throw's turn
inline constexpr double kHoldTime = 0.6;
inline constexpr double kSealedHold = 0.5;

// One square of the lattice: where it sits in the viewport, its side, and how long it waits.
// `drift` and `spin` are the fall's own motion once the wait is up; a blast square ignores
// them and is thrown instead (`blast_speed` nonzero marks one).
struct Cell {
    double x = 0.0;
    double y = 0.0;
    double size = 0.0;
    double delay = 0.0;
    double drift = 0.0;
    double spin = 0.0;
    // The press-to-skip throw: the unit direction away from the press, the speed it left at,
    // and the turn it keeps. `blast_offset` is the damped distance it has covered.
    double blast_dx = 0.0;
    double blast_dy = 0.0;
    double blast_speed = 0.0;
    double blast_spin = 0.0;
};

// A square's side is the viewport's width over twelve, so the columns always tile exactly.
[[nodiscard]] inline double cell_side(double width) {
    return width > 0.0 ? width / static_cast<double>(kColumns) : 0.0;
}

// How many rows the viewport needs: rounded up, so the last row reaches past the bottom edge
// rather than leaving a strip of world.
[[nodiscard]] inline int32_t row_count(double width, double height) {
    const double side = cell_side(width);
    if (side <= 0.0 || height <= 0.0) return 0;
    return static_cast<int32_t>(std::ceil(height / side));
}

// A deterministic 0..1 roll for one cell and one purpose: the lattice's drift and spin are
// the game's own `randf_range` rolls, kept per-square so a run repeats.
[[nodiscard]] inline double cell_roll(uint32_t index, uint32_t salt) {
    uint32_t h = index * 2654435761u + salt * 2246822519u + 0x9E3779B9u;
    h ^= h >> 16;
    h *= 2246822519u;
    h ^= h >> 13;
    return static_cast<double>(h & 0xFFFFFFu) / 16777216.0;
}

// The lattice for a viewport, written top row first, with the BOTTOM row's delay at zero: the
// wall is eaten away from underneath rather than dissolving everywhere at once. `jitter` is
// 0..1 per square from the caller's own generator; `capacity` bounds the write, and the count
// returned is what was written.
[[nodiscard]] inline int32_t build_lattice(Cell* out, int32_t capacity, double width,
                                           double height, const double* jitter) {
    const int32_t rows = row_count(width, height);
    const double side = cell_side(width);
    if (out == nullptr || capacity <= 0 || rows <= 0) return 0;
    int32_t count = 0;
    for (int32_t row = 0; row < rows; ++row) {
        const double depth = static_cast<double>(rows - 1 - row);
        for (int32_t col = 0; col < kColumns && count < capacity; ++col, ++count) {
            Cell& cell = out[count];
            cell.x = static_cast<double>(col) * side;
            cell.y = static_cast<double>(row) * side;
            cell.size = side;
            const double roll = jitter != nullptr ? jitter[count] : 0.0;
            cell.delay = depth * kRevealRowStagger + roll * kRevealSpread;
            cell.drift = (cell_roll(static_cast<uint32_t>(count), 1u) - 0.5) * 2.0 *
                         kRevealDrift;
            cell.spin = (cell_roll(static_cast<uint32_t>(count), 2u) - 0.5) * 2.0 *
                        kRevealSpin;
        }
    }
    return count;
}

// The press-to-skip: the lattice is thrown away from `press` at `kBlastSpeed` with the game's
// own speed and spin spreads. The pile is not what the player is looking at -- the lattice
// covers the screen by construction -- so the blast throws the lattice, delays cleared.
inline void blast_lattice(Cell* cells, int32_t count, double press_x, double press_y) {
    if (cells == nullptr || count <= 0) return;
    for (int32_t i = 0; i < count; ++i) {
        Cell& cell = cells[i];
        const double cx = cell.x + cell.size * 0.5;
        const double cy = cell.y + cell.size * 0.5;
        double dx = cx - press_x;
        double dy = cy - press_y;
        const double len = std::sqrt(dx * dx + dy * dy);
        if (len < 1.0) {
            const double angle = cell_roll(static_cast<uint32_t>(i), 3u) * 6.283185307179586;
            dx = std::cos(angle);
            dy = std::sin(angle);
        } else {
            dx /= len;
            dy /= len;
        }
        const double vary = cell_roll(static_cast<uint32_t>(i), 4u) * 2.0 - 1.0;
        cell.delay = 0.0;
        cell.blast_dx = dx;
        cell.blast_dy = dy;
        cell.blast_speed = kBlastSpeed * (1.0 + vary * kBlastVary);
        cell.blast_spin = (cell_roll(static_cast<uint32_t>(i), 5u) * 2.0 - 1.0) * kBlastSpin;
        cell.drift = 0.0;
        cell.spin = 0.0;
    }
}

// How far a square has fallen `age` seconds into the reveal: nothing until its delay is up,
// then the game's constant acceleration from rest.
[[nodiscard]] inline double fall_offset(double age, double delay) {
    const double t = age - delay;
    if (t <= 0.0) return 0.0;
    return 0.5 * kRevealAccel * t * t;
}

// A square is gone once its top edge has passed the viewport's bottom. `origin_y` is where it
// started, `side` its size.
[[nodiscard]] inline bool has_fallen(double origin_y, double /*side*/, double age, double delay,
                                     double height) {
    return origin_y + fall_offset(age, delay) >= height;
}

// The blast: a square is thrown away from the press at `speed`, losing speed to drag rather
// than to gravity. The offset is the closed form of the damped motion the game integrates.
[[nodiscard]] inline double blast_offset(double speed, double age, double damp = kBlastDamp) {
    if (age <= 0.0) return 0.0;
    // integral of speed * exp(-damp * t): speed/damp * (1 - exp(-damp * age))
    const double d = damp > 1e-6 ? damp : 1e-6;
    return speed / d * (1.0 - std::exp(-d * age));
}

// Whether a square thrown from the centre is still worth drawing: a margin wider than the
// square keeps a spinning corner from popping out a frame after it was called gone.
[[nodiscard]] inline bool blast_on_screen(double x, double y, double side, double margin,
                                          double width, double height) {
    const double reach = side * 0.75;
    return x + reach > -margin && x - reach < width + margin && y + reach > -margin &&
           y - reach < height + margin;
}

}  // namespace farlands::ui::curtain

#endif  // FARLANDS_UI_CURTAIN_MATH_HPP
