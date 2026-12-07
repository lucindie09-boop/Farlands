#ifndef FARLANDS_GODOT_BINDINGS_UI_BLOCK_CURTAIN_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_UI_BLOCK_CURTAIN_INTERNAL_HPP

#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <limits>

// The curtain's numbers, shared by the pieces it is split into: the transition, the
// physics world, the coverage measurements and the drawing. They are the script's own
// constants, named as they were, because each is a measured quantity and the comment
// beside it is what the number means.
namespace VoxelEngine::curtain {

// One row more than fills the screen: enough that the sheet covers rather than exactly
// fits, small enough that the pile is not under so much pressure that the solver keeps it
// awake forever.
inline constexpr int kExtraRows = 1;

// Gravity as a multiple of the project's 2D gravity. Also a collision budget: a screen
// and a half of drop at this rate ends at about 3,100 px/s, which is 10 px per step at
// the rate this effect runs at.
inline constexpr double kGravityScale = 4.4;
inline constexpr double kEntrySpeedVary = 25.0;
// A block a twelfth of the screen wide turns over slowly: fast spin is the strongest cue
// for "small and light".
inline constexpr double kSpinMin = 0.3;
inline constexpr double kSpinMax = 1.4;

inline constexpr double kHoldTime = 0.6;

// Rest is displacement, not reported velocity: a buried block reports hundreds of pixels
// a second while its position does not change (the solver pushing back as hard as gravity
// pulls), which is a limit cycle and not motion.
inline constexpr double kStillRadius = 8.0;
inline constexpr double kStillAngle = 0.2;
inline constexpr double kStillTime = 0.06;
// A block may only join the pile with less than this much overlap, or a crush becomes
// permanent.
inline constexpr double kCrushLimit = 6.0;

inline constexpr double kTopStillTime = 0.3;
inline constexpr double kTopStillSlack = 0.25;
inline constexpr double kCoverFill = 0.9;

// Two pixels between scanlines on a 1080p screen: anything narrower is not a gap a player
// can see.
inline constexpr double kSealLineStep = 2.0;
inline constexpr double kSealLineSlack = 0.45;

// At the project's 60 Hz a block landing at 3,100 px/s moves over fifty pixels between two
// contact checks — a third of the block — so the solver discovers the floor late. Five
// times the rate makes that step ten pixels, with the same gravity, masses and friction.
inline constexpr int kCoverTicks = 300;

inline constexpr double kBackingTime = 0.1;
inline constexpr double kRevealBackingTime = 0.12;

// Fuses, not schedule, and on the wall clock: a pile that will not report itself settled
// must not strand the transition. Each ends the phase it guards by moving forward.
inline constexpr double kCoverFuse = 4.0;
inline constexpr double kHoldFuse = 2.0;
inline constexpr double kRevealGuard = 1.5;

inline constexpr double kSealedHold = 0.5;

// The collider is smaller than the drawn square, so the solver has the gap that stops a
// packed pile from being driven through itself.
inline constexpr double kPhysScale = 0.86;
inline constexpr double kFallScale = 0.92;
inline constexpr double kSealRate = 2.4;
// A ceiling for the swell, not the goal: past the point where the wall closes, so
// reaching it means something went wrong.
inline constexpr double kMaxScale = 3.4;
inline constexpr double kCoverTarget = 1.0;
inline constexpr double kSealSample = 0.06;
inline constexpr int kSealCells = 160;
inline constexpr int kSealRows = 90;

inline constexpr double kRevealAccel = 3800.0;
inline constexpr double kRevealRowStagger = 0.045;
inline constexpr double kRevealSpread = 0.06;
inline constexpr double kRevealDrift = 45.0;
inline constexpr double kRevealSpin = 1.1;

inline constexpr double kBlastSpeed = 2900.0;
inline constexpr double kBlastVary = 0.28;
inline constexpr double kBlastSpin = 7.0;
inline constexpr double kBlastDamp = 1.5;
// A thrown block that has left the screen is done; the margin keeps a corner of a spinning
// square from popping out a frame after it was called gone.
inline constexpr double kBlastMargin = 8.0;

// The wall is pure black, every block of it: variation here reads as texture, and texture
// is the one thing a cover must not have.
[[nodiscard]] inline godot::Color cell_color() { return godot::Color(0, 0, 0, 1); }

inline constexpr double kInfinity = std::numeric_limits<double>::infinity();

// `Vector2.INF` in the script: a press with no position (a pad's) and the anchor a fresh
// stroke has not got yet.
[[nodiscard]] inline godot::Vector2 no_point() {
    return godot::Vector2(kInfinity, kInfinity);
}

[[nodiscard]] inline bool is_point(const godot::Vector2& value) {
    return value.x != kInfinity || value.y != kInfinity;
}

} // namespace VoxelEngine::curtain

#endif // FARLANDS_GODOT_BINDINGS_UI_BLOCK_CURTAIN_INTERNAL_HPP
