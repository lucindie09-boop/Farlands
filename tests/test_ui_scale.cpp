// One screen scale for every panel: the game's rule, whole pixels per unit.

#include "doctest.h"

#include "ui/ui_scale.hpp"

using farlands::ui::ui_scale::centered_origin;
using farlands::ui::ui_scale::chosen;
using farlands::ui::ui_scale::edge_origin;
using farlands::ui::ui_scale::kDefaultScale;
using farlands::ui::ui_scale::screen_scale;

TEST_CASE("with no choice stored the scale is the game's default, 2x") {
    CHECK(screen_scale(-1) == kDefaultScale);
    CHECK(screen_scale(-1) == 2.0f);
}

TEST_CASE("the General page's four choices are 1x to 4x, whatever the window") {
    CHECK(screen_scale(0) == 1.0f);
    CHECK(screen_scale(1) == 2.0f);
    CHECK(screen_scale(2) == 3.0f);
    CHECK(screen_scale(3) == 4.0f);
    // A stale value past the last choice stays on the last choice.
    CHECK(screen_scale(9) == 4.0f);
}

TEST_CASE("the game's own value is a whole number inside its clamp") {
    CHECK(chosen(2.6f) == 3.0f);
    CHECK(chosen(0.2f) == 1.0f);
    CHECK(chosen(9.0f) == 8.0f);
}

TEST_CASE("a panel is centred on a whole unit, so no slot lands on a half pixel") {
    // 218 units at 2x in a 1910-pixel window: 955 units across, (955 - 218) / 2 = 368.5,
    // floored to 368 units, 736 pixels.
    CHECK(centered_origin(1910.0f, 218.0f, 2.0f) == 736.0f);
    // An even viewport has nothing to snap.
    CHECK(centered_origin(1152.0f, 218.0f, 2.0f) == 358.0f);
    // A panel wider than the window starts left of it rather than clamping.
    CHECK(centered_origin(300.0f, 218.0f, 2.0f) < 0.0f);
}

TEST_CASE("the hotbar is on the scale grid and flush with the bottom edge") {
    // 182 x 22 units, the size of `hotbar.png`, at 2x in a 1152 x 648 window.
    CHECK(centered_origin(1152.0f, 182.0f, 2.0f) == 394.0f);
    CHECK(edge_origin(648.0f, 22.0f, 0.0f, 2.0f) == 604.0f);
    // An odd viewport still lands the bar on whole units.
    CHECK(centered_origin(1151.0f, 182.0f, 2.0f) == 392.0f);
    CHECK(edge_origin(649.0f, 22.0f, 0.0f, 2.0f) == 604.0f);
    // An inset lifts the row that many units off the edge.
    CHECK(edge_origin(648.0f, 22.0f, 8.0f, 2.0f) == 588.0f);
}
