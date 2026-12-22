// colour_wheel pins the VHS-circle picker's math against Godot's ColorPicker
// (SHAPE_VHS_CIRCLE): the hue ramp, the rim/centre hit-test and the value strip.

#include "doctest.h"

#include "ui/colour_wheel.hpp"

#include <cmath>

namespace {

bool near(float a, float b, float tol = 0.001f) { return std::abs(a - b) <= tol; }

}  // namespace

TEST_CASE("hsv_to_rgb hits the six hue primaries") {
    using farlands::ui::colour_wheel::hsv_to_rgb;
    const auto red = hsv_to_rgb({0.0f, 1.0f, 1.0f});
    CHECK(near(red.r, 1.0f));
    CHECK(near(red.g, 0.0f));
    CHECK(near(red.b, 0.0f));
    const auto yellow = hsv_to_rgb({1.0f / 6.0f, 1.0f, 1.0f});
    CHECK(near(yellow.r, 1.0f));
    CHECK(near(yellow.g, 1.0f));
    CHECK(near(yellow.b, 0.0f));
    const auto green = hsv_to_rgb({2.0f / 6.0f, 1.0f, 1.0f});
    CHECK(near(green.r, 0.0f));
    CHECK(near(green.g, 1.0f));
    CHECK(near(green.b, 0.0f));
    const auto cyan = hsv_to_rgb({3.0f / 6.0f, 1.0f, 1.0f});
    CHECK(near(cyan.r, 0.0f));
    CHECK(near(cyan.g, 1.0f));
    CHECK(near(cyan.b, 1.0f));
    const auto blue = hsv_to_rgb({4.0f / 6.0f, 1.0f, 1.0f});
    CHECK(near(blue.r, 0.0f));
    CHECK(near(blue.g, 0.0f));
    CHECK(near(blue.b, 1.0f));
    const auto magenta = hsv_to_rgb({5.0f / 6.0f, 1.0f, 1.0f});
    CHECK(near(magenta.r, 1.0f));
    CHECK(near(magenta.g, 0.0f));
    CHECK(near(magenta.b, 1.0f));
}

TEST_CASE("the wheel's rim is the pure hue and its centre is white") {
    using farlands::ui::colour_wheel::wheel_rgb;
    const auto rim = wheel_rgb(0.0f, 1.0f, 1.0f);
    CHECK(near(rim.r, 1.0f));
    CHECK(near(rim.g, 0.0f));
    CHECK(near(rim.b, 0.0f));
    const auto mid = wheel_rgb(0.0f, 0.5f, 1.0f);
    CHECK(near(mid.r, 1.0f));
    CHECK(near(mid.g, 0.5f));
    CHECK(near(mid.b, 0.5f));
    const auto centre = wheel_rgb(0.7f, 0.0f, 1.0f);
    CHECK(near(centre.r, 1.0f));
    CHECK(near(centre.g, 1.0f));
    CHECK(near(centre.b, 1.0f));
    const auto dim = wheel_rgb(0.0f, 1.0f, 0.5f);
    CHECK(near(dim.r, 0.5f));
    CHECK(near(dim.g, 0.0f));
    CHECK(near(dim.b, 0.0f));
}

TEST_CASE("pick reads hue from the angle and saturation from the radius") {
    using farlands::ui::colour_wheel::pick;
    float h = -1.0f;
    float s = -1.0f;
    // Rim to the right is red: angle 0, saturation 1.
    CHECK(pick(50.0f, 50.0f, 50.0f, 100.0f, 50.0f, h, s));
    CHECK(near(h, 0.0f));
    CHECK(near(s, 1.0f));
    // Straight down is a quarter turn (y is down, as in Godot's Control space).
    CHECK(pick(50.0f, 50.0f, 50.0f, 50.0f, 100.0f, h, s));
    CHECK(near(h, 0.25f));
    CHECK(near(s, 1.0f));
    // Left is half a turn, up is three quarters.
    CHECK(pick(50.0f, 50.0f, 50.0f, 0.0f, 50.0f, h, s));
    CHECK(near(h, 0.5f));
    CHECK(near(s, 1.0f));
    CHECK(pick(50.0f, 50.0f, 50.0f, 50.0f, 0.0f, h, s));
    CHECK(near(h, 0.75f, 0.002f));
    CHECK(near(s, 1.0f));
    // Half-way out along the same ray halves the saturation.
    CHECK(pick(50.0f, 50.0f, 50.0f, 75.0f, 50.0f, h, s));
    CHECK(near(h, 0.0f));
    CHECK(near(s, 0.5f));
    // Outside the disc the event is ignored, as Godot's _uv_input returns early.
    CHECK_FALSE(pick(50.0f, 50.0f, 50.0f, 101.0f, 50.0f, h, s));
}

TEST_CASE("cursor_pos round-trips through pick") {
    using farlands::ui::colour_wheel::cursor_pos;
    using farlands::ui::colour_wheel::pick;
    float x = 0.0f;
    float y = 0.0f;
    cursor_pos(50.0f, 50.0f, 50.0f, 0.3f, 0.6f, x, y);
    float h = 0.0f;
    float s = 0.0f;
    CHECK(pick(50.0f, 50.0f, 50.0f, x, y, h, s));
    CHECK(near(h, 0.3f, 0.002f));
    CHECK(near(s, 0.6f, 0.002f));
}

TEST_CASE("the value strip fades to black and its marker inverts the hue") {
    using farlands::ui::colour_wheel::strip_marker_rgb;
    using farlands::ui::colour_wheel::strip_rgb;
    using farlands::ui::colour_wheel::strip_value;
    const auto top = strip_rgb(0.0f, 1.0f, 0.0f);
    CHECK(near(top.r, 1.0f));
    CHECK(near(top.g, 0.0f));
    CHECK(near(top.b, 0.0f));
    const auto bottom = strip_rgb(0.0f, 1.0f, 1.0f);
    CHECK(near(bottom.r, 0.0f));
    CHECK(near(bottom.g, 0.0f));
    CHECK(near(bottom.b, 0.0f));
    const auto mid = strip_rgb(0.0f, 1.0f, 0.5f);
    CHECK(near(mid.r, 0.5f));
    CHECK(near(strip_value(0.0f), 1.0f));
    CHECK(near(strip_value(1.0f), 0.0f));
    const auto marker = strip_marker_rgb(0.0f, 0.5f);
    // hsv(0, 1, 0.5) is (0.5, 0, 0); inverted it is (0.5, 1, 1).
    CHECK(near(marker.r, 0.5f));
    CHECK(near(marker.g, 1.0f));
    CHECK(near(marker.b, 1.0f));
}

TEST_CASE("rgb_to_hsv round-trips hsv_to_rgb") {
    using farlands::ui::colour_wheel::hsv_to_rgb;
    using farlands::ui::colour_wheel::rgb_to_hsv;
    const auto back = rgb_to_hsv(hsv_to_rgb({0.7f, 0.4f, 0.9f}));
    CHECK(near(back.h, 0.7f, 0.002f));
    CHECK(near(back.s, 0.4f, 0.002f));
    CHECK(near(back.v, 0.9f, 0.002f));
    const auto grey = rgb_to_hsv({0.3f, 0.3f, 0.3f});
    CHECK(near(grey.s, 0.0f));
    CHECK(near(grey.v, 0.3f));
}
