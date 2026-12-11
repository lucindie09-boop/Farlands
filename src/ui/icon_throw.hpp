#ifndef FARLANDS_UI_ICON_THROW_HPP
#define FARLANDS_UI_ICON_THROW_HPP

// The departure effect: HUD art that leaves WHOLE.
//
// Transcribed from `godot_bindings/ui_icon_throw.cpp`, which replaced
// `scripts/ui_icon_throw.gd`. A dropped item is in transit, not destroyed, so what leaves the
// slot is one piece -- the art the slot was drawing -- and it tumbles as it goes. This header
// is the arithmetic with no engine type in it: the two renderers give it their own clock and
// draw the pieces their own way.
//
// The constants are the game's, written for a 16-unit icon and multiplied by the caller's
// scale, so the throw is as strong in pixels as the icon is big. Gravity, lift and push are
// lengths and scale; the turn, the drag and the clock are already in the shape's own terms and
// do not, which keeps the arc the same at every scale.

#include <cstdint>
#include <vector>

namespace farlands {
namespace ui {
namespace icon_throw {

// The motion, in screen pixels and seconds. The game's own numbers.
inline constexpr double kGravity = 460.0;
inline constexpr double kLift = 175.0;
inline constexpr double kLiftVary = 0.25;
inline constexpr double kPush = 60.0;
inline constexpr double kPushVary = 0.35;
inline constexpr double kDrag = 1.4;
inline constexpr double kSpin = 4.2;
inline constexpr double kSpinVary = 0.45;
inline constexpr double kLife = 1.8;
inline constexpr double kFade = 0.2;
// One piece per press. The cap only bounds a pile-up from a key held down while older pieces
// are still in the air.
inline constexpr int32_t kMaxPieces = 16;

struct Piece {
    // The piece's middle, in the caller's pixels, and its side length.
    double cx = 0.0;
    double cy = 0.0;
    double size = 16.0;
    // Pixels a second.
    double vx = 0.0;
    double vy = 0.0;
    // Radians, and radians a second.
    double angle = 0.0;
    double spin = 0.0;
    double age = 0.0;
    double life = kLife;
    // The caller's bottom edge: a piece past it is gone.
    double exit_y = 0.0;
    // Pixels a second squared, the scaled kGravity.
    double gravity = 0.0;
    // The caller's own label -- which icon this piece is. The rule never reads it.
    int32_t tag = 0;
};

// One throw, from a slot. `side` is -1..1 for which way it leaves the slot; `lift_roll`,
// `push_roll` and `spin_roll` are the caller's three random draws in [0, 1), so the rule is
// testable and two runs can be made to agree. A scale of zero or less is taken as 0.05: a
// weaker throw, never one that leaves the piece where it was drawn.
class Thrower {
public:
    // The piece's start is its middle. False when the cap is already reached.
    bool launch(double cx, double cy, double size, double side, double exit_y, double scale,
                double lift_roll, double push_roll, double spin_roll, int32_t tag = 0);

    // One step. True while any piece is still in the air. A piece goes when its life is up or
    // when its bottom edge has passed `exit_y`.
    bool advance(double delta);

    // The fade the drawing applies: 1 until the last `kFade` seconds, then down to 0.
    [[nodiscard]] static double alpha(const Piece& piece);

    [[nodiscard]] int32_t count() const { return static_cast<int32_t>(pieces_.size()); }
    [[nodiscard]] const std::vector<Piece>& pieces() const { return pieces_; }
    void clear() { pieces_.clear(); }

private:
    std::vector<Piece> pieces_;
};

} // namespace icon_throw
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_ICON_THROW_HPP
