#include "core/frustum_planes.hpp"

#include "doctest.h"

// What this pins is the one thing a frustum cull gets wrong quietly: the signs in
// the plane extraction. A flipped near plane draws the world behind the camera and
// culls the world in front of it, and nothing crashes -- it looks like the renderer
// lost the terrain. The cases below are built from Vulkan's projection (Y down,
// depth 0..1) and a camera at the origin looking down -Z, which for this camera is
// a plain identity view, so the view-projection is the projection itself.
//
// `visible` is allowed to be wrong in one direction only: saying "visible" when the
// box is outside costs a draw call, saying "culled" when it is inside costs a hole.

using farlands::frustum::Aabb;
using farlands::frustum::extract;
using farlands::frustum::Planes;
using farlands::frustum::perspective;
using farlands::frustum::visible;

namespace {

constexpr float kFovY = 70.0f * 3.14159265358979f / 180.0f;
constexpr float kAspect = 16.0f / 9.0f;
constexpr float kNear = 0.1f;
constexpr float kFar = 100.0f;

Planes camera_at_origin_looking_down_neg_z() {
    float view_projection[16];
    perspective(view_projection, kFovY, kAspect, kNear, kFar);
    Planes planes;
    extract(view_projection, planes);
    return planes;
}

Aabb box(float x, float y, float z, float half) {
    Aabb b;
    b.center[0] = x;
    b.center[1] = y;
    b.center[2] = z;
    b.half_extents[0] = half;
    b.half_extents[1] = half;
    b.half_extents[2] = half;
    return b;
}

} // namespace

TEST_CASE("a chunk in front of the camera is visible") {
    // Nothing straddles: at z = -10 the frustum is about 12.4 wide and 7.0 tall, so
    // a 1-block box at the centre is inside every plane. This is the case that a
    // wrong near-plane sign (row3+row2, OpenGL's form) would wrongly cull.
    const Planes planes = camera_at_origin_looking_down_neg_z();
    CHECK(visible(planes, box(0.0f, 0.0f, -10.0f, 1.0f)));
}

TEST_CASE("a chunk behind the camera is culled") {
    // Vulkan depth 0..1 makes the near plane `z >= 0`, which is row 2 alone. With
    // OpenGL's -1..1 form the same box would be kept, so this is the case that
    // pins the depth convention rather than the geometry.
    const Planes planes = camera_at_origin_looking_down_neg_z();
    CHECK_FALSE(visible(planes, box(0.0f, 0.0f, 10.0f, 1.0f)));
}

TEST_CASE("a chunk past the far plane is culled") {
    // The far plane is row3 - row2; with the wrong sign the far plane points into
    // the world and this box survives, while everything near the camera disappears.
    const Planes planes = camera_at_origin_looking_down_neg_z();
    CHECK_FALSE(visible(planes, box(0.0f, 0.0f, -600.0f, 1.0f)));
}

TEST_CASE("a chunk straddling the side of the frustum is kept") {
    // The left plane is row3 + row0, i.e. `x >= z / (focal/aspect)`: at z = -10 the
    // edge sits at x = -12.4. The box spans x from -14 to -12 with a half extent of
    // 1, so most of it is outside and part of it is in -- a cull that tested the
    // centre instead of the support point would drop it, and the world's edge would
    // pop in and out as the camera turned.
    const Planes planes = camera_at_origin_looking_down_neg_z();
    CHECK(visible(planes, box(-13.0f, 0.0f, -10.0f, 1.0f)));
}

TEST_CASE("a chunk behind the camera but reaching past the near plane is kept") {
    // The centre is at +z, so a centre-only test culls it; the box's -z corner is at
    // -1.5, well in front of the near plane at -0.1, and part of it is therefore on
    // screen. This is the support-point rule stated as a case.
    const Planes planes = camera_at_origin_looking_down_neg_z();
    Aabb straddling = box(0.0f, 0.0f, 0.5f, 1.0f);
    straddling.half_extents[2] = 2.0f;
    CHECK(visible(planes, straddling));
}
