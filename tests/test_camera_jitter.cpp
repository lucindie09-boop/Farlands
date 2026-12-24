// The camera effect's arithmetic: a held step, a bounded offset, and no offset when off.

#include "doctest.h"

#include "render/camera_jitter.hpp"
#include "src/client/render/vk_scene.hpp"

#include <cmath>

using farlands::render::camera_jitter_offset;
using farlands::render::jitter_hash;

TEST_CASE("camera jitter: a step holds, then changes, and never leaves its strength") {
    float first[2] = {0.0f, 0.0f};
    float same[2] = {0.0f, 0.0f};
    float next[2] = {0.0f, 0.0f};
    // 24 shakes a second: two samples inside one step are one offset.
    camera_jitter_offset(0.010, 0.02, 24.0, first);
    camera_jitter_offset(0.030, 0.02, 24.0, same);
    camera_jitter_offset(0.060, 0.02, 24.0, next);
    CHECK(first[0] == same[0]);
    CHECK(first[1] == same[1]);
    CHECK(first[0] != next[0]);
    CHECK(std::fabs(first[0]) <= 0.02f);
    CHECK(std::fabs(first[1]) <= 0.02f);
    CHECK(std::fabs(next[0]) <= 0.02f);
    CHECK(std::fabs(next[1]) <= 0.02f);
}

TEST_CASE("camera jitter: off is zero, and the hash spans both signs") {
    float out[2] = {1.0f, 1.0f};
    camera_jitter_offset(1.0, 0.0, 24.0, out);
    CHECK(out[0] == 0.0f);
    CHECK(out[1] == 0.0f);
    camera_jitter_offset(1.0, 0.02, 0.0, out);
    CHECK(out[0] == 0.0f);
    CHECK(out[1] == 0.0f);

    bool negative = false;
    bool positive = false;
    for (uint32_t step = 0; step < 64; ++step) {
        const double value = jitter_hash(step, 1u);
        CHECK(value >= -1.0);
        CHECK(value <= 1.0);
        if (value < 0.0) negative = true;
        if (value > 0.0) positive = true;
    }
    CHECK(negative);
    CHECK(positive);
}

TEST_CASE("flight run: waits for settle, moves at 32 blocks/s, and stops after the given seconds") {
    vk1::detail::Camera camera;
    vk1::detail::FlightRun flight(true, 1.0, camera.x);
    // Not ready: the camera waits out the fill and the flight clock has not started.
    flight.step(camera, 0.25, false);
    CHECK_FALSE(flight.started);
    CHECK_FALSE(flight.finished);
    CHECK(camera.x == 0.0f);
    // Ready: 0.25 s at 32 blocks/s is 8 blocks, and the clock runs.
    flight.step(camera, 0.25, true);
    CHECK(flight.started);
    CHECK(flight.frames == 1u);
    CHECK(camera.x > 7.999f);
    CHECK(camera.x < 8.001f);
    CHECK_FALSE(flight.finished);
    flight.step(camera, 0.5, true);
    CHECK_FALSE(flight.finished);
    flight.step(camera, 0.5, true);
    CHECK(flight.finished);
    CHECK(flight.frames == 3u);
    CHECK(camera.x > 39.99f);
    CHECK(camera.x < 40.01f);
    // A finished flight does not keep moving, and a disabled one never does.
    flight.step(camera, 1.0, true);
    CHECK(camera.x > 39.99f);
    CHECK(camera.x < 40.01f);
    vk1::detail::Camera still;
    vk1::detail::FlightRun off(false, 0.0, still.x);
    off.step(still, 1.0, true);
    CHECK(still.x == 0.0f);
}
