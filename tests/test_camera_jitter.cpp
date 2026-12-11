// The camera effect's arithmetic: a held step, a bounded offset, and no offset when off.

#include "doctest.h"

#include "render/camera_jitter.hpp"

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
