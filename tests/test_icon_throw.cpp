#include "ui/icon_throw.hpp"

#include "doctest.h"

#include <cmath>

using farlands::ui::icon_throw::Piece;
using farlands::ui::icon_throw::Thrower;

namespace {

bool near(double a, double b, double tolerance = 1e-9) {
    return std::fabs(a - b) <= tolerance;
}

} // namespace

TEST_CASE("icon throw: a piece leaves the slot with the game's lift and push") {
    Thrower thrower;
    CHECK(thrower.launch(100.0, 200.0, 16.0, 1.0, 648.0, 1.0, 0.5, 0.5, 0.5));
    CHECK(thrower.count() == 1);
    const Piece& piece = thrower.pieces()[0];
    // A middle roll is the constant itself: no variance either way.
    CHECK(near(piece.vx, 60.0));
    CHECK(near(piece.vy, -175.0));
    CHECK(near(piece.gravity, 460.0));
    CHECK(near(piece.spin, 4.2));
    CHECK(near(piece.cx, 100.0));
    CHECK(near(piece.cy, 200.0));
    CHECK(near(piece.size, 16.0));
    CHECK(piece.age == 0.0);
}

TEST_CASE("icon throw: one step is the game's order, gravity then drag then move") {
    Thrower thrower;
    thrower.launch(100.0, 200.0, 16.0, 1.0, 648.0, 1.0, 0.5, 0.5, 0.5);
    CHECK(thrower.advance(0.1));
    const Piece& piece = thrower.pieces()[0];
    CHECK(near(piece.vy, -175.0 + 46.0));
    // Drag moves the velocity toward zero, then the position by the dragged velocity.
    const double dragged = 60.0 - 60.0 * 0.14;
    CHECK(near(piece.cx, 100.0 + dragged * 0.1));
    CHECK(near(piece.cy, 200.0 - 129.0 * 0.1));
    CHECK(near(piece.angle, 0.42));
    CHECK(near(piece.age, 0.1));
}

TEST_CASE("icon throw: the side picks the direction and the spin follows it") {
    Thrower left;
    left.launch(0.0, 0.0, 16.0, -1.0, 100.0, 1.0, 0.5, 0.5, 0.9);
    CHECK(left.pieces()[0].vx < 0.0);
    CHECK(left.pieces()[0].spin < 0.0);

    Thrower straight;
    straight.launch(0.0, 0.0, 16.0, 0.0, 100.0, 1.0, 0.5, 0.5, 0.0);
    CHECK(near(straight.pieces()[0].vx, 0.0));
    CHECK(straight.pieces()[0].spin > 0.0);
}

TEST_CASE("icon throw: a scale of zero is a weak throw, not a piece left in the slot") {
    Thrower thrower;
    thrower.launch(0.0, 0.0, 16.0, 1.0, 100.0, 0.0, 0.5, 0.5, 0.5);
    CHECK(thrower.count() == 1);
    // The clamp is 0.05, so the lift is 5% of the constant and the piece still leaves.
    CHECK(near(thrower.pieces()[0].vy, -8.75));
    CHECK(near(thrower.pieces()[0].gravity, 23.0));
}

TEST_CASE("icon throw: the fade is the last fifth of a second") {
    Piece piece;
    piece.life = 1.8;
    piece.age = 0.0;
    CHECK(Thrower::alpha(piece) == 1.0);
    piece.age = 1.5;
    CHECK(Thrower::alpha(piece) == 1.0);
    piece.age = 1.7;
    CHECK(near(Thrower::alpha(piece), 0.5));
    piece.age = 1.8;
    CHECK(near(Thrower::alpha(piece), 0.0));
}

TEST_CASE("icon throw: a piece leaves when its life is up or it passes the bottom edge") {
    Thrower past;
    past.launch(0.0, 100.0, 16.0, 1.0, 110.0, 1.0, 0.5, 0.5, 0.5);
    // Falling from 100 with real gravity is well past a bottom edge at 110 after a second.
    CHECK_FALSE(past.advance(1.0));
    CHECK(past.count() == 0);

    Thrower inside;
    inside.launch(0.0, 0.0, 16.0, 0.0, 10'000.0, 1.0, 0.5, 0.5, 0.5);
    CHECK(inside.advance(1.0));
    CHECK(inside.count() == 1);

    Thrower aged;
    aged.launch(0.0, 0.0, 16.0, 0.0, 10'000.0, 1.0, 0.5, 0.5, 0.5);
    CHECK_FALSE(aged.advance(1.8));
    CHECK(aged.count() == 0);
}

TEST_CASE("icon throw: the cap bounds a key held down") {
    Thrower thrower;
    int32_t launched = 0;
    for (int32_t i = 0; i < 40; ++i) {
        if (thrower.launch(0.0, 0.0, 16.0, 1.0, 1000.0, 1.0, 0.5, 0.5, 0.5)) {
            ++launched;
        }
    }
    CHECK(launched == farlands::ui::icon_throw::kMaxPieces);
    CHECK(thrower.count() == farlands::ui::icon_throw::kMaxPieces);
}

TEST_CASE("icon throw: a cleared thrower has nothing to advance") {
    Thrower thrower;
    thrower.launch(0.0, 0.0, 16.0, 1.0, 1000.0, 1.0, 0.5, 0.5, 0.5);
    thrower.clear();
    CHECK_FALSE(thrower.advance(0.016));
    CHECK(thrower.count() == 0);
}
