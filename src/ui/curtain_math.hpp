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
inline constexpr double kRevealGuard = 1.5;         // a reveal that will not finish ends here
inline constexpr double kBlastSpeed = 2900.0;
inline constexpr double kBlastDamp = 1.5;
inline constexpr double kBlastMargin = 8.0;
inline constexpr double kHoldTime = 0.6;
inline constexpr double kSealedHold = 0.5;

// One square of the lattice: where it sits in the viewport, its side, and how long it waits.
struct Cell {
    double x = 0.0;
    double y = 0.0;
    double size = 0.0;
    double delay = 0.0;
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
        }
    }
    return count;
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
[[nodiscard]] inline bool has_fallen(double origin_y, double side, double age, double delay,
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
