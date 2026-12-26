#include "ui/icon_throw.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace farlands {
namespace ui {
namespace icon_throw {

bool Thrower::launch(double cx, double cy, double size, double side, double exit_y, double scale,
                     double lift_roll, double push_roll, double spin_roll, int32_t tag) {
    if (static_cast<int32_t>(pieces_.size()) >= kMaxPieces) {
        return false;
    }
    // The game clamps here too: a zero scale would leave the piece on top of the slot.
    scale = std::fmax(scale, 0.05);
    const double lift = kLift * scale * (1.0 - kLiftVary + 2.0 * kLiftVary * lift_roll);
    const double push = kPush * scale * (1.0 - kPushVary + 2.0 * kPushVary * push_roll);
    // The spin follows the throw: a piece pushed off to one side turns that way, and one
    // thrown straight up takes whichever way its roll says.
    const double spin_dir = std::abs(side) > 1e-6 ? (side > 0.0 ? 1.0 : -1.0)
                                                  : (spin_roll < 0.5 ? 1.0 : -1.0);
    Piece piece;
    piece.cx = cx;
    piece.cy = cy;
    piece.size = size;
    piece.vx = side * push;
    piece.vy = -lift;
    piece.spin = spin_dir * kSpin * (1.0 - kSpinVary + 2.0 * kSpinVary * spin_roll);
    piece.exit_y = exit_y;
    piece.gravity = kGravity * scale;
    piece.tag = tag;
    pieces_.push_back(piece);
    return true;
}

bool Thrower::advance(double delta) {
    if (delta <= 0.0) {
        return !pieces_.empty();
    }
    for (size_t i = pieces_.size(); i > 0; --i) {
        Piece& piece = pieces_[i - 1];
        piece.age += delta;
        piece.vy += piece.gravity * delta;
        piece.vx -= piece.vx * std::fmin(kDrag * delta, 1.0);
        piece.cx += piece.vx * delta;
        piece.cy += piece.vy * delta;
        piece.angle += piece.spin * delta;
        if (piece.age >= piece.life || piece.cy - piece.size * 0.5 > piece.exit_y) {
            pieces_[i - 1] = pieces_.back();
            pieces_.pop_back();
        }
    }
    return !pieces_.empty();
}

double Thrower::alpha(const Piece& piece) {
    const double left = piece.life - piece.age;
    if (left < kFade) {
        return std::clamp(left / kFade, 0.0, 1.0);
    }
    return 1.0;
}

} // namespace icon_throw
} // namespace ui
} // namespace farlands
