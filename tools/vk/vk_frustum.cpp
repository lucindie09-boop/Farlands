#include "tools/vk/vk_frustum.hpp"

namespace vk1 {
namespace frustum {
namespace {

// Row r of a column-major matrix: (m[r], m[4+r], m[8+r], m[12+r]).
void row(const float m[16], int r, float out[4]) {
    out[0] = m[r];
    out[1] = m[4 + r];
    out[2] = m[8 + r];
    out[3] = m[12 + r];
}

void add_rows(const float a[4], const float b[4], float out[4]) {
    for (int i = 0; i < 4; ++i) out[i] = a[i] + b[i];
}

void sub_rows(const float a[4], const float b[4], float out[4]) {
    for (int i = 0; i < 4; ++i) out[i] = a[i] - b[i];
}

} // namespace

void extract(const float view_projection[16], Planes& out) {
    float r0[4], r1[4], r2[4], r3[4];
    row(view_projection, 0, r0);
    row(view_projection, 1, r1);
    row(view_projection, 2, r2);
    row(view_projection, 3, r3);

    // Gribb-Hartmann: a clip-space condition `w >= x` is `row3 - row0 >= 0` once
    // the clip coordinate is written out, and so on around the six sides.
    add_rows(r3, r0, out.p[0]);  // -w <= x
    sub_rows(r3, r0, out.p[1]);  //  x <= w
    add_rows(r3, r1, out.p[2]);  // -w <= y
    sub_rows(r3, r1, out.p[3]);  //  y <= w
    // Depth 0..1: 0 <= z <= w, so the near plane is `z >= 0` -- row 2 alone.
    for (int i = 0; i < 4; ++i) out.p[4][i] = r2[i];
    sub_rows(r3, r2, out.p[5]);  //  z <= w
}

bool visible(const Planes& planes, const Aabb& box) {
    for (int i = 0; i < 6; ++i) {
        const float* plane = planes.p[i];
        // The support point: for a positive coefficient take the box's maximum on
        // that axis, for a negative one the minimum. If even that corner is behind
        // the plane, every corner is.
        const float px = plane[0] >= 0.0f ? box.center[0] + box.half_extents[0]
                                          : box.center[0] - box.half_extents[0];
        const float py = plane[1] >= 0.0f ? box.center[1] + box.half_extents[1]
                                          : box.center[1] - box.half_extents[1];
        const float pz = plane[2] >= 0.0f ? box.center[2] + box.half_extents[2]
                                          : box.center[2] - box.half_extents[2];
        if (plane[0] * px + plane[1] * py + plane[2] * pz + plane[3] < 0.0f) {
            return false;
        }
    }
    return true;
}

} // namespace frustum
} // namespace vk1
