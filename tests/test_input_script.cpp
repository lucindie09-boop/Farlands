// The scripted-input CLI syntax: `vk_input_script.hpp`'s parsers, checked with no window
// and no GPU. The frame-loop half (injecting the held state into `Window`) is exercised by
// the `--input` and `--pointer` runs recorded in docs/archive/v1-runs.md.

#include "doctest.h"

#include "src/client/platform/vk_input_script.hpp"

#include <cmath>
#include <string>

using vk1::Key;
using vk1::MouseButton;
using namespace vk1::detail;

namespace {

bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

} // namespace

TEST_CASE("input script: key presses parse seconds, name and optional hold") {
    InputEvent event;
    CHECK(parse_input_event("0.5,W", event));
    CHECK(near(event.at, 0.5));
    CHECK(near(event.hold, 0.1));
    CHECK_FALSE(event.mouse);
    CHECK_FALSE(event.pointer);
    CHECK(event.key == Key::kW);

    CHECK(parse_input_event("1.25,Mouse:Left,0.2", event));
    CHECK(near(event.at, 1.25));
    CHECK(near(event.hold, 0.2));
    CHECK(event.mouse);
    CHECK(event.button == MouseButton::kLeft);

    CHECK(parse_input_event("2, Shift , 0.5", event));
    CHECK(event.key == Key::kLeftShift);
    CHECK(near(event.hold, 0.5));

    // A malformed event is refused rather than defaulted into something that fires.
    CHECK_FALSE(parse_input_event("1", event));
    CHECK_FALSE(parse_input_event("abc,W", event));
    CHECK_FALSE(parse_input_event("-1,W", event));
    CHECK_FALSE(parse_input_event("1,NoSuchKey", event));
    CHECK_FALSE(parse_input_event("1,W,0", event));
    CHECK_FALSE(parse_input_event("1,W,-1", event));
    CHECK_FALSE(parse_input_event("1,W,abc", event));
}

TEST_CASE("input script: pointer moves carry a time and two coordinates") {
    InputEvent event;
    CHECK(parse_pointer_event("0.25,576,324", event));
    CHECK(event.pointer);
    CHECK(near(event.at, 0.25));
    CHECK(near(event.x, 576.0));
    CHECK(near(event.y, 324.0));

    CHECK_FALSE(parse_pointer_event("0.25,576", event));
    CHECK_FALSE(parse_pointer_event("x,576,324", event));
    CHECK_FALSE(parse_pointer_event("0.25,abc,324", event));
    CHECK_FALSE(parse_pointer_event("-1,576,324", event));
    CHECK_FALSE(parse_pointer_event("0.25,576,324,extra", event));
}
