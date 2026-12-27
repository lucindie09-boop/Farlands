#ifndef FARLANDS_RENDER_CROSSHAIR_SHAPE_HPP
#define FARLANDS_RENDER_CROSSHAIR_SHAPE_HPP

#include <cstdint>

namespace VoxelEngine {

// The crosshair's geometry, as screen-pixel rectangles. Pure: no engine types and no
// drawing, so tests/test_crosshair_shape.cpp can pin it.
//
// The geometry is reproduced exactly from the crosshair's own draw rules.

// One arm segment, as the two end points the draw takes.
struct CrosshairSpan {
    int32_t x0 = 0;
    int32_t y0 = 0;
    int32_t x1 = 0;
    int32_t y1 = 0;
};

struct CrosshairShape {
    bool has_cross = false;
    int32_t span_count = 0;
    CrosshairSpan spans[4]{};
    // Arm thickness in screen pixels. It is also what the centre offsets are
    // derived from, so the drawing code is handed the same number the geometry
    // used rather than recomputing it.
    int32_t thickness = 1;
    // When the arms are turned the spans are LOCAL to the centre and the caller
    // applies the rotation about it; otherwise they are absolute screen pixels.
    // That is the draw's own split: a rotation re-bases
    // every segment, a plain one draws them where they are.
    bool cross_turned = false;
    double cross_degrees = 0.0;

    bool has_dot = false;
    int32_t dot_x = 0;
    int32_t dot_y = 0;
    int32_t dot_size = 0;
    bool dot_turned = false;
    double dot_degrees = 0.0;
};

// `width` is the arm thickness, `segment` the arm's length and `gap` the space
// between the arm and the centre, all in screen pixels; `dot_size` is the dot's
// side. `dot_reference` (the `cross_dot_collision` setting) makes the arms start
// at the dot's edge instead of the cross's own, and puts them in gap mode even
// with a zero gap.
[[nodiscard]] CrosshairShape shape_of(int32_t centre_x, int32_t centre_y, bool cross_on, int32_t width,
                                      int32_t segment, int32_t gap, bool top_line, bool dot_on,
                                      int32_t dot_size, double cross_degrees, double dot_degrees,
                                      bool dot_reference);

} // namespace VoxelEngine

#endif // FARLANDS_RENDER_CROSSHAIR_SHAPE_HPP
