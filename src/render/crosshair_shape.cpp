#include "render/crosshair_shape.hpp"

#include <cmath>

namespace VoxelEngine {
namespace {

// The script's `floori(float(size - 1) / 2.0)`: the centre offset for a marker of
// `size` pixels, which is what puts a 2-pixel arm one pixel either side of its
// middle rather than two.
[[nodiscard]] int32_t centre_offset(int32_t size) {
    return static_cast<int32_t>(std::floor(static_cast<double>(size - 1) / 2.0));
}

} // namespace

CrosshairShape shape_of(int32_t centre_x, int32_t centre_y, bool cross_on, int32_t width,
                        int32_t segment, int32_t gap, bool top_line, bool dot_on, int32_t dot_size,
                        double cross_degrees, double dot_degrees, bool dot_reference) {
    CrosshairShape shape;
    shape.thickness = width;

    if (cross_on) {
        shape.has_cross = true;
        const int32_t half_thickness = centre_offset(width);
        // With the dot present and referenced, the arms are measured from the dot's
        // own edge, so the reticle cannot draw over the mark it is marking.
        const bool reference_dot = dot_on && dot_reference;
        const int32_t half = reference_dot ? centre_offset(dot_size) : half_thickness;
        if (reference_dot || gap > 0) {
            shape.spans[0] = CrosshairSpan{centre_x - half - gap - segment, centre_y,
                                           centre_x - half - gap - 1, centre_y};
            shape.spans[1] = CrosshairSpan{centre_x + half + gap + 1, centre_y,
                                           centre_x + half + gap + segment, centre_y};
            shape.spans[2] = CrosshairSpan{centre_x, centre_y + half + gap + 1,
                                           centre_x, centre_y + half + gap + segment};
            shape.span_count = 3;
            if (top_line) {
                shape.spans[3] = CrosshairSpan{centre_x, centre_y - half - gap - segment,
                                               centre_x, centre_y - half - gap - 1};
                shape.span_count = 4;
            }
        } else {
            // No gap and nothing to reference: the two arms run through the cross's
            // own width, which is what gives the reticle its single unbroken line.
            const int32_t left = centre_x - half_thickness;
            const int32_t right = left + width - 1;
            const int32_t up = centre_y - half_thickness;
            const int32_t down = up + width - 1;
            shape.spans[0] = CrosshairSpan{left - segment, centre_y, right + segment, centre_y};
            shape.spans[1] = CrosshairSpan{centre_x, down, centre_x, down + segment};
            shape.span_count = 2;
            if (top_line) {
                shape.spans[2] = CrosshairSpan{centre_x, up - segment, centre_x, up};
                shape.span_count = 3;
            }
        }
        shape.cross_turned = cross_degrees != 0.0;
        shape.cross_degrees = cross_degrees;
        if (shape.cross_turned) {
            for (int32_t i = 0; i < shape.span_count; ++i) {
                shape.spans[i].x0 -= centre_x;
                shape.spans[i].x1 -= centre_x;
                shape.spans[i].y0 -= centre_y;
                shape.spans[i].y1 -= centre_y;
            }
        }
    }

    if (dot_on) {
        shape.has_dot = true;
        shape.dot_size = dot_size;
        shape.dot_turned = dot_degrees != 0.0;
        shape.dot_degrees = dot_degrees;
        const int32_t offset = centre_offset(dot_size);
        // A turned dot is drawn at the origin under the same centre transform the
        // arms would use; an unturned one goes where it lands.
        shape.dot_x = shape.dot_turned ? -offset : centre_x - offset;
        shape.dot_y = shape.dot_turned ? -offset : centre_y - offset;
    }

    return shape;
}

} // namespace VoxelEngine
