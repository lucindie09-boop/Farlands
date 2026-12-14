// `core/look.hpp`: the mouse-look rule, both signs, the clamp and the default.
//
// The numbers here are worked out from the rule and not recorded: 100 pixels at 0.003 rad a
// pixel is 0.3 rad, and 0.3 rad is 17.188 degrees. The signs are the point of the file -- a V1
// camera turns right on a positive dx and looks up on a negative dy -- so each is pinned once,
// with the opposite sign checked too.

#include "doctest.h"

#include "core/look.hpp"

#include <cmath>

namespace {

constexpr float kEpsilon = 1e-6f;

bool near(float a, float b) { return std::fabs(a - b) < kEpsilon; }

} // namespace

TEST_CASE("look: a rightward move turns right and a downward move looks down") {
    float yaw = 0.0f;
    float pitch = 0.0f;
    farlands::look::apply_look(yaw, pitch, 100.0, 0.0);
    CHECK(near(yaw, 0.3f));
    CHECK(near(pitch, 0.0f));

    // A negative dx is a leftward move: yaw decreases.
    yaw = 0.0f;
    farlands::look::apply_look(yaw, pitch, -100.0, 0.0);
    CHECK(near(yaw, -0.3f));

    // A positive dy is downward: pitch decreases, because pitch is positive looking up.
    yaw = 0.0f;
    pitch = 0.0f;
    farlands::look::apply_look(yaw, pitch, 0.0, 100.0);
    CHECK(near(yaw, 0.0f));
    CHECK(near(pitch, -0.3f));

    // A negative dy is upward.
    pitch = 0.0f;
    farlands::look::apply_look(yaw, pitch, 0.0, -100.0);
    CHECK(near(pitch, 0.3f));
}

TEST_CASE("look: a zero delta changes nothing") {
    float yaw = 0.4f;
    float pitch = -0.2f;
    farlands::look::apply_look(yaw, pitch, 0.0, 0.0);
    CHECK(near(yaw, 0.4f));
    CHECK(near(pitch, -0.2f));
}

TEST_CASE("look: the default sensitivity is the game's, and it is what a caller gets") {
    CHECK(near(farlands::look::kDefaultSensitivity, 0.003f));
    float yaw = 0.0f;
    float pitch = 0.0f;
    // The two-argument form is the defaulted one: 1000 pixels is 3 radians.
    farlands::look::apply_look(yaw, pitch, 1000.0, 0.0);
    CHECK(near(yaw, 3.0f));
}

TEST_CASE("look: the pitch clamps at both ends and the yaw keeps going") {
    float yaw = 0.0f;
    float pitch = 0.0f;
    // Far past the top: the pitch stops at the game's +90 degrees and the yaw is not affected.
    farlands::look::apply_look(yaw, pitch, 10.0, -100000.0);
    CHECK(near(pitch, farlands::look::kMaxPitch));
    CHECK(near(pitch, 90.0f * farlands::look::kDegreesToRadians));

    // Far past the bottom.
    yaw = 0.0f;
    pitch = 0.0f;
    farlands::look::apply_look(yaw, pitch, 0.0, 100000.0);
    CHECK(near(pitch, -farlands::look::kMaxPitch));

    // A caller's own clamp is used instead of the default one, which is how the arrow keys keep
    // their 89 degrees without a second copy of this function.
    yaw = 0.0f;
    pitch = 0.0f;
    const float eighty_nine = 89.0f * farlands::look::kDegreesToRadians;
    farlands::look::apply_look(yaw, pitch, 0.0, 100000.0, farlands::look::kDefaultSensitivity,
                               eighty_nine);
    CHECK(near(pitch, -eighty_nine));
    CHECK(pitch > -farlands::look::kMaxPitch);
}

TEST_CASE("look: the sensitivity range is the game's settings range") {
    CHECK(near(farlands::look::kMinSensitivity, 0.001f));
    CHECK(near(farlands::look::kMaxSensitivity, 0.01f));
    CHECK(near(farlands::look::kSensitivityStep, 0.001f));
    // The highest sensitivity moves ten pixels per hundred at the low end, and the lowest one
    // moves one: the range is a factor of ten, which is what the step count says.
    float yaw = 0.0f;
    float pitch = 0.0f;
    farlands::look::apply_look(yaw, pitch, 100.0, 0.0, farlands::look::kMaxSensitivity);
    CHECK(near(yaw, 1.0f));
    yaw = 0.0f;
    farlands::look::apply_look(yaw, pitch, 100.0, 0.0, farlands::look::kMinSensitivity);
    CHECK(near(yaw, 0.1f));
}
