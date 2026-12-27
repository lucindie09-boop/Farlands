#ifndef FARLANDS_UI_CURTAIN_BODIES_TYPES_HPP
#define FARLANDS_UI_CURTAIN_BODIES_TYPES_HPP

// -----------------------------------------------------------------------------
// The curtain pile's shared types: the sheet and physics constants, the body
// record, the sim state and the tiny PRNG the sheet is sprinkled with. Split
// out of `curtain_bodies.hpp` (the 500-line cap) so the integrator
// (`curtain_bodies.hpp`) and the seal read (`curtain_bodies_seal.hpp`) can both
// see them.
// -----------------------------------------------------------------------------

#include "ui/curtain_math.hpp"

#include <cstdint>

namespace farlands::ui::curtain {

// The sheet's own bounds: one row more than fills the screen plus room for a tall
// window.
inline constexpr int32_t kBodyMaxRows = 40;
inline constexpr int32_t kBodyCapacity = kColumns * kBodyMaxRows;

// The pile's physics constants.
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

// The substep: 300 Hz, so a landing block never moves far enough in one step to
// tunnel, and three contact passes a step so a pile's weight has somewhere to go.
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
    // The cover measurement: how much of the sheet is on screen and whether the pile's
    // top has stopped moving.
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

} // namespace farlands::ui::curtain

#endif // FARLANDS_UI_CURTAIN_BODIES_TYPES_HPP
