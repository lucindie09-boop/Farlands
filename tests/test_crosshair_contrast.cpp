#include "doctest.h"

#include "render/crosshair_contrast.hpp"

using farlands::render::crosshair::Rgb;

TEST_CASE("the reticle's colour is the shader's abs(bg - chosen)") {
    // The shader draws `col = abs(bg - cross_color.rgb)`: a white mark on a white
    // block is black, and on a black block it is white again.
    const Rgb white = farlands::render::crosshair::against({1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f});
    CHECK(white.r == doctest::Approx(0.0f));
    CHECK(white.g == doctest::Approx(0.0f));
    CHECK(white.b == doctest::Approx(0.0f));

    const Rgb dark = farlands::render::crosshair::against({0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f});
    CHECK(dark.r == doctest::Approx(1.0f));
    CHECK(dark.g == doctest::Approx(1.0f));
    CHECK(dark.b == doctest::Approx(1.0f));

    // A red mark on a red block turns cyan: the complement the rule promises.
    const Rgb red = farlands::render::crosshair::against({0.8f, 0.1f, 0.1f}, {1.0f, 0.0f, 0.0f});
    CHECK(red.r == doctest::Approx(0.2f));
    CHECK(red.g == doctest::Approx(0.1f));
    CHECK(red.b == doctest::Approx(0.1f));
}

TEST_CASE("the luminance weights are Rec. 709 and the halo takes the far end") {
    CHECK(farlands::render::crosshair::luminance({1.0f, 1.0f, 1.0f}) == doctest::Approx(1.0f));
    CHECK(farlands::render::crosshair::luminance({0.0f, 0.0f, 0.0f}) == doctest::Approx(0.0f));
    // Green carries most of the weight; blue almost none.
    CHECK(farlands::render::crosshair::luminance({0.0f, 1.0f, 0.0f}) == doctest::Approx(0.7152f));
    CHECK(farlands::render::crosshair::luminance({0.0f, 0.0f, 1.0f}) == doctest::Approx(0.0722f));

    const Rgb on_light = farlands::render::crosshair::halo({0.9f, 0.9f, 0.9f});
    CHECK(on_light.r < 0.1f);
    const Rgb on_dark = farlands::render::crosshair::halo({0.1f, 0.1f, 0.1f});
    CHECK(on_dark.r > 0.9f);
    // 0.45 is the shader's midpoint, and a background at it takes the dark halo.
    const Rgb at_midpoint = farlands::render::crosshair::halo({0.45f, 0.45f, 0.45f});
    CHECK(at_midpoint.r < 0.1f);
}
