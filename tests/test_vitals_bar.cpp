// The two rows above the hotbar: the heart states, the bubble states and the grid they sit on.

#include "doctest.h"

#include "ui/vitals_bar.hpp"

using farlands::ui::vitals::Heart;
using farlands::ui::vitals::air_visible;
using farlands::ui::vitals::bubble_filled;
using farlands::ui::vitals::heart_state;
using farlands::ui::vitals::hearts_left;
using farlands::ui::vitals::kMaxAir;
using farlands::ui::vitals::kMaxHealth;
using farlands::ui::vitals::sprite_end;
using farlands::ui::vitals::sprite_offset;

TEST_CASE("a heart is full at two halves of its own and half at one") {
    // Full health: every heart full.
    CHECK(heart_state(20, 0) == Heart::kFull);
    CHECK(heart_state(20, 9) == Heart::kFull);
    // One half-heart lost: the LAST heart is the half one, the row fills from the left.
    CHECK(heart_state(19, 9) == Heart::kHalf);
    CHECK(heart_state(19, 8) == Heart::kFull);
    // A whole heart gone: the last heart is empty, the one before it full.
    CHECK(heart_state(18, 9) == Heart::kEmpty);
    CHECK(heart_state(18, 8) == Heart::kFull);
    // Dead: nothing drawn lit, and no tricks with negative numbers.
    CHECK(heart_state(0, 0) == Heart::kEmpty);
    CHECK(heart_state(-4, 0) == Heart::kEmpty);

    // The count a line can quote: 20 is ten hearts, 19 is ten (nine and a half), 18 is nine.
    CHECK(hearts_left(kMaxHealth) == 10);
    CHECK(hearts_left(19) == 10);
    CHECK(hearts_left(18) == 9);
    CHECK(hearts_left(1) == 1);
    CHECK(hearts_left(0) == 0);
    CHECK(hearts_left(99) == 10);
}

TEST_CASE("the row is a 9-texel sprite on an 8-texel pitch, so neighbours share an outline") {
    CHECK(sprite_offset(0) == 0.0);
    CHECK(sprite_offset(1) == 8.0);
    CHECK(sprite_end(1) == 17.0);
    // Ten sprites span 81 texels, not 90: the shared columns are what make the row one row.
    CHECK(sprite_end(9) == 81.0);
}

TEST_CASE("a bubble is a tenth of the breath, and the row shows only while it is not full") {
    // Full breath: no row at all, which is what a player on dry land sees.
    CHECK_FALSE(air_visible(kMaxAir, kMaxAir));
    CHECK(air_visible(kMaxAir - 1, kMaxAir));
    // A bubble counts as full at the top of its own tenth: 30 ticks of 300.
    CHECK(bubble_filled(30, kMaxAir, 0));
    CHECK_FALSE(bubble_filled(29, kMaxAir, 0));
    CHECK(bubble_filled(300, kMaxAir, 9));
    CHECK_FALSE(bubble_filled(299, kMaxAir, 9));
    // A tenth gone: nine bubbles and the tenth dark, not ten and one.
    CHECK(bubble_filled(270, kMaxAir, 8));
    CHECK_FALSE(bubble_filled(270, kMaxAir, 9));
    // No breath at all: every bubble empty, and nothing divides by a maximum of zero.
    CHECK_FALSE(bubble_filled(0, kMaxAir, 0));
    CHECK_FALSE(bubble_filled(10, 0, 0));
    // A maximum that is not the sim's own still fills in ten even shares.
    CHECK(bubble_filled(20, 100, 1));
    CHECK_FALSE(bubble_filled(19, 100, 1));
}
