// The debug overlays' geometry: which chunk cells a border lattice covers, and where a body's
// box sits above its feet. Plain numbers, no window.

#include "doctest.h"

#include "render/debug_marks.hpp"

#include <cmath>

namespace {

// A float corner against a decimal literal: the two are equal to a ten-thousandth, not to the
// bit, because 9.7f widened to a double is 9.699999809265137.
bool near(double a, double b) { return std::abs(a - b) < 1e-4; }

}  // namespace

TEST_CASE("a chunk cell is floored, not truncated") {
    using VoxelEngine::debug_marks::chunk_of;
    CHECK(chunk_of(0.0f, 32) == 0);
    CHECK(chunk_of(31.9f, 32) == 0);
    CHECK(chunk_of(32.0f, 32) == 1);
    CHECK(chunk_of(-0.5f, 32) == -1);
    CHECK(chunk_of(-32.0f, 32) == -1);
    CHECK(chunk_of(-32.5f, 32) == -2);
    // The build knob's own width, not a 32 written here.
    CHECK(chunk_of(20.0f, 16) == 1);
}

TEST_CASE("the chunk lattice is a square of boxes around the camera") {
    using namespace VoxelEngine::debug_marks;
    Box boxes[81]{};
    const int32_t count = chunk_boxes(40.0f, -5.0f, 1, 32, 240.0f, 264.0f, boxes, 81);
    CHECK(count == 9);
    // The camera is in chunk (1, -1), so the lattice runs from cell (0, -2) to (2, 0).
    CHECK(near(boxes[0].min.x, 0.0));
    CHECK(near(boxes[0].min.z, -64.0));
    CHECK(near(boxes[0].max.x, 32.0));
    CHECK(near(boxes[0].max.z, -32.0));
    CHECK(near(boxes[0].min.y, 240.0));
    CHECK(near(boxes[0].max.y, 264.0));
    CHECK(near(boxes[8].min.x, 64.0));
    CHECK(near(boxes[8].min.z, 0.0));
    // A radius of zero is the camera's own cell.
    CHECK(chunk_boxes(40.0f, -5.0f, 0, 32, 0.0f, 1.0f, boxes, 81) == 1);
    CHECK(near(boxes[0].min.x, 32.0));
    CHECK(near(boxes[0].min.z, -32.0));
    // The capacity bounds the write rather than overrunning it.
    CHECK(chunk_boxes(40.0f, -5.0f, 2, 32, 0.0f, 1.0f, boxes, 4) == 4);
    CHECK(chunk_boxes(40.0f, -5.0f, -1, 32, 0.0f, 1.0f, boxes, 81) == 0);
}

TEST_CASE("a body's box stands on its feet") {
    using namespace VoxelEngine::debug_marks;
    const Box box = body_box(farlands::Vec3{10.0f, 64.0f, -3.0f});
    CHECK(near(box.min.x, 9.7));
    CHECK(near(box.min.y, 64.0));
    CHECK(near(box.min.z, -3.3));
    CHECK(near(box.max.x, 10.3));
    CHECK(near(box.max.y, 65.8));
    CHECK(near(box.max.z, -2.7));
    // A body of another size is the same rule with its own numbers.
    const Box tall = body_box(farlands::Vec3{0.0f, 0.0f, 0.0f}, farlands::Vec3{1.0f, 2.0f, 1.0f});
    CHECK(near(tall.min.x, -0.5));
    CHECK(near(tall.max.y, 2.0));
}
