// One screen scale for every panel: the HUD's own rule, pulled out of the frame.

#include "doctest.h"

#include "ui/ui_scale.hpp"

using farlands::ui::ui_scale::choice_multiplier;
using farlands::ui::ui_scale::chosen;
using farlands::ui::ui_scale::screen_scale;

TEST_CASE("the HUD is three times at the height it was designed at") {
    CHECK(screen_scale(648.0f, -1) == 3.0f);
    CHECK(screen_scale(648.0f, 1) == 3.0f);
}

TEST_CASE("a short window keeps the floor and a tall one grows") {
    CHECK(screen_scale(200.0f, -1) == 2.0f);
    CHECK(screen_scale(864.0f, -1) == 4.0f);
}

TEST_CASE("the General page's four choices are half-steps on the automatic size") {
    CHECK(choice_multiplier(-1) == 1.0f);
    CHECK(choice_multiplier(0) == 0.5f);
    CHECK(choice_multiplier(1) == 1.0f);
    CHECK(choice_multiplier(3) == 2.0f);
    CHECK(screen_scale(648.0f, 3) == 6.0f);
}

TEST_CASE("the game's own value is a whole number between one and four") {
    CHECK(chosen(2.6f) == 3.0f);
    CHECK(chosen(0.2f) == 1.0f);
    CHECK(chosen(9.0f) == 4.0f);
}
