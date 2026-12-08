#pragma once

// The camera the far-hole diagnostic projects with, in the core's own types.
//
// The diagnostic needs three things from the engine's camera: where it is, the
// basis that turns a world point into view space (and back), and the projection
// that turns view space into clip space. The first two are a `farlands::Mat3`
// and a `Vec3`; the third is a 4x4, which `core/base_types.hpp` has no type for.
//
// `Mat4` is here rather than in `src/core/` because this is the only user, and
// it deliberately holds TWO matrices -- the projection and its inverse -- both
// built by the caller from the engine's own `Projection`. The arithmetic in this
// file is then only the multiply the engine does (`x*col0 + y*col1 + z*col2 +
// w*col3`), never an inversion: the numbers the diagnostic reports were measured
// against `Projection::inverse()`, and a second inversion written here would be a
// different function reported under the same name.

#include "core/base_types.hpp"

namespace VoxelEngine {

// Column-major, as the engine stores its Projection: `columns[i]` is column i.
struct Mat4 {
    farlands::Vec4 columns[4]{};

    [[nodiscard]] farlands::Vec4 xform(const farlands::Vec4& v) const {
        return farlands::Vec4{
            columns[0].x * v.x + columns[1].x * v.y + columns[2].x * v.z + columns[3].x * v.w,
            columns[0].y * v.x + columns[1].y * v.y + columns[2].y * v.z + columns[3].y * v.w,
            columns[0].z * v.x + columns[1].z * v.y + columns[2].z * v.z + columns[3].z * v.w,
            columns[0].w * v.x + columns[1].w * v.y + columns[2].w * v.z + columns[3].w * v.w};
    }
};

struct FarHoleCamera {
    farlands::Vec3 eye{};
    // World -> camera space. The caller takes these two from the camera's
    // `affine_inverse()`, so a basis with scale is handled by the engine rather
    // than by assuming an orthonormal transpose here.
    farlands::Mat3 view_basis{};
    farlands::Vec3 view_origin{};
    // Camera space -> world, for the ray directions.
    farlands::Mat3 basis{};
    farlands::Vec3 origin{};
    Mat4 projection{};
    Mat4 projection_inverse{};
    bool orthogonal = false;
    // The screen pass runs only when both are at least 1 pixel.
    farlands::Vec2 viewport{};
};

} // namespace VoxelEngine
