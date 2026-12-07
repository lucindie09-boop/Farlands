// The crosshair's geometry, pinned by hand against the script it was ported from.
//
// scripts/crosshair.gd built the same rectangles from the same numbers, and
// probes/probe_crosshair_shot.gd recorded the frame hash of seventeen settings
// states before it was deleted. That probe is the real proof; these cases are the
// ones a hash cannot explain when it moves — which arm started where, and why.
#include "doctest.h"
#include "render/crosshair_shape.hpp"

using VoxelEngine::CrosshairShape;
using VoxelEngine::CrosshairSpan;
using VoxelEngine::shape_of;

namespace {

constexpr int32_t kCx = 100;
constexpr int32_t kCy = 50;

CrosshairShape cross_only(int32_t width, int32_t segment, int32_t gap, bool top_line) {
    return shape_of(kCx, kCy, true, width, segment, gap, top_line, false, 0, 0.0, 0.0, true);
}

bool same_span(const CrosshairSpan& span, int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    return span.x0 == x0 && span.y0 == y0 && span.x1 == x1 && span.y1 == y1;
}

} // namespace

TEST_CASE("crosshair: a one-pixel-wide arm is centred on the pixel, not beside it") {
    const CrosshairShape shape = cross_only(1, 4, 0, true);
    CHECK(shape.has_cross);
    CHECK(shape.span_count == 3);
    // width 1 has centre offset 0, so the bar runs through the centre pixel itself.
    CHECK(same_span(shape.spans[0], 96, 50, 104, 50));
    CHECK(same_span(shape.spans[1], 100, 50, 100, 54));
    CHECK(same_span(shape.spans[2], 100, 46, 100, 50));
    CHECK(shape.thickness == 1);
    CHECK_FALSE(shape.cross_turned);
}

TEST_CASE("crosshair: a wider arm keeps an odd centre and spans its own width") {
    const CrosshairShape shape = cross_only(3, 4, 0, true);
    // offset 1: left 99, right 101, so the arm's thickness is the middle pixel plus
    // one either side, and the horizontal bar joins both ends.
    CHECK(same_span(shape.spans[0], 95, 50, 105, 50));
    CHECK(same_span(shape.spans[1], 100, 51, 100, 55));
    CHECK(same_span(shape.spans[2], 100, 45, 100, 49));
}

TEST_CASE("crosshair: the top line is the only arm that can be left off") {
    const CrosshairShape shape = cross_only(2, 4, 0, false);
    CHECK(shape.span_count == 2);
    CHECK(same_span(shape.spans[0], 96, 50, 105, 50));
    // width 2 spans rows 50..51, so the downward arm starts at the bar's lower row.
    CHECK(same_span(shape.spans[1], 100, 51, 100, 55));
}

TEST_CASE("crosshair: a gap is measured from the arm's edge, not the centre") {
    const CrosshairShape shape = cross_only(2, 4, 3, true);
    // width 2 -> offset 0, so the gap alone separates the arm from the centre pixel.
    CHECK(same_span(shape.spans[0], 93, 50, 96, 50));
    CHECK(same_span(shape.spans[1], 104, 50, 107, 50));
    CHECK(same_span(shape.spans[2], 100, 54, 100, 57));
    CHECK(same_span(shape.spans[3], 100, 43, 100, 46));
}

TEST_CASE("crosshair: a referenced dot pushes the arms out to the dot's edge") {
    // width 2, dot 4: the arms start at half the dot plus the gap, not at the arms'
    // own half-width, so the reticle cannot draw over the mark it marks.
    const CrosshairShape shape =
        shape_of(kCx, kCy, true, 2, 4, 0, true, true, 4, 0.0, 0.0, true);
    CHECK(shape.span_count == 4);
    CHECK(same_span(shape.spans[0], 95, 50, 98, 50));
    CHECK(same_span(shape.spans[1], 102, 50, 105, 50));
    CHECK(same_span(shape.spans[2], 100, 52, 100, 55));
    CHECK(same_span(shape.spans[3], 100, 45, 100, 48));
}

TEST_CASE("crosshair: an unreferenced dot leaves the arms where they were") {
    const CrosshairShape shape =
        shape_of(kCx, kCy, true, 2, 4, 0, true, true, 4, 0.0, 0.0, false);
    CHECK(same_span(shape.spans[0], 96, 50, 105, 50));
    CHECK(same_span(shape.spans[1], 100, 51, 100, 55));
    CHECK(shape.has_dot);
}

TEST_CASE("crosshair: turned arms are handed over in local coordinates") {
    const CrosshairShape shape =
        shape_of(kCx, kCy, true, 3, 4, 0, true, false, 0, 15.0, 0.0, true);
    CHECK(shape.cross_turned);
    CHECK(shape.cross_degrees == 15.0);
    // The same rectangles as the unturned case, around zero: the caller rotates.
    CHECK(same_span(shape.spans[0], -5, 0, 5, 0));
    CHECK(same_span(shape.spans[1], 0, 1, 0, 5));
    CHECK(same_span(shape.spans[2], 0, -5, 0, -1));
}

TEST_CASE("crosshair: an unturned dot is placed where it lands") {
    const CrosshairShape shape =
        shape_of(kCx, kCy, false, 2, 4, 0, true, true, 3, 0.0, 0.0, true);
    CHECK_FALSE(shape.has_cross);
    CHECK(shape.has_dot);
    CHECK_FALSE(shape.dot_turned);
    CHECK(shape.dot_x == 99);
    CHECK(shape.dot_y == 49);
    CHECK(shape.dot_size == 3);
}

TEST_CASE("crosshair: a turned dot is local too, so the same transform draws it") {
    const CrosshairShape shape =
        shape_of(kCx, kCy, false, 2, 4, 0, true, true, 3, 0.0, 30.0, true);
    CHECK(shape.dot_turned);
    CHECK(shape.dot_degrees == 30.0);
    CHECK(shape.dot_x == -1);
    CHECK(shape.dot_y == -1);
}

TEST_CASE("crosshair: a four-pixel dot takes its lower-right pixel as the extra") {
    // offset floor((4-1)/2) = 1, so a 4-wide square sits one pixel up-left of centre;
    // that is what the script's floori did and what keeps odd and even sizes apart.
    const CrosshairShape shape =
        shape_of(kCx, kCy, false, 2, 4, 0, false, true, 4, 0.0, 0.0, true);
    CHECK(shape.dot_x == 99);
    CHECK(shape.dot_y == 49);
}

TEST_CASE("crosshair: nothing on draws nothing") {
    const CrosshairShape shape = shape_of(kCx, kCy, false, 2, 4, 0, true, false, 3, 0.0, 0.0, true);
    CHECK_FALSE(shape.has_cross);
    CHECK_FALSE(shape.has_dot);
    CHECK(shape.span_count == 0);
}
