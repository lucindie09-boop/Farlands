// The debug screen's two conversions: the day clock and a usage percentage. The
// edges are the reason they are here -- the day's last second rounds to midnight,
// a negative reading means "no counter", and a non-finite one is not a time.
#include "ui/debug_readout.hpp"

#include "doctest.h"

#include <cmath>
#include <limits>

using farlands::ui::debug_readout::minutes_of_day;
using farlands::ui::debug_readout::percent_whole;

TEST_CASE("the day clock reads the fraction as a minute of the day") {
    CHECK(minutes_of_day(0.0) == 0);
    CHECK(minutes_of_day(0.5) == 720);
    CHECK(minutes_of_day(0.25) == 360);
    CHECK(minutes_of_day(0.75) == 1080);
    // 23:59, the last minute the screen can print before the wrap.
    CHECK(minutes_of_day(0.9993) == 1439);
}

TEST_CASE("the day's last second rounds to midnight rather than to 24:00") {
    CHECK(minutes_of_day(0.99999) == 0);
    CHECK(minutes_of_day(0.9999999) == 0);
}

TEST_CASE("a day_time past the day or below zero wraps into it") {
    CHECK(minutes_of_day(1.5) == 720);
    CHECK(minutes_of_day(2.0) == 0);
    CHECK(minutes_of_day(-0.25) == 1080);
    CHECK(minutes_of_day(-1.0) == 0);
}

TEST_CASE("a non-finite day_time is not a time") {
    CHECK(minutes_of_day(std::nan("")) == -1);
    CHECK(minutes_of_day(std::numeric_limits<double>::infinity()) == -1);
    CHECK(minutes_of_day(-std::numeric_limits<double>::infinity()) == -1);
}

TEST_CASE("a usage percentage rounds to a whole number and keeps its sign") {
    CHECK(percent_whole(0.0) == 0);
    CHECK(percent_whole(12.4) == 12);
    CHECK(percent_whole(12.6) == 13);
    // Half rounds away from zero, which is what the screen's llround did.
    CHECK(percent_whole(0.5) == 1);
    CHECK(percent_whole(99.5) == 100);
    // "No counter" stays negative so the caller can print "-" instead of 0%.
    CHECK(percent_whole(-1.0) == -1);
}
