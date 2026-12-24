#include "src/client/render/vk_far_hole_camera.hpp"

#include <cmath>

// The mesh layer's camera, and the one inversion it needs. See the header.

namespace vk1 {
namespace detail {

namespace {

using VoxelEngine::Mat4;
using farlands::Vec4;

// The projection V1 draws with, column-major, exactly as `view_projection` builds it: the
// Vulkan Y flip and the 0..1 depth row included.
Mat4 projection_of(const Camera& camera, float aspect) {
    const float fov_y = kFieldOfViewDegrees * kDegreesToRadians;
    const float near_plane = 0.1f;
    const float far_plane = camera.far_plane;
    const float focal = 1.0f / std::tan(fov_y * 0.5f);
    Mat4 out{};
    out.columns[0] = Vec4{focal / (aspect > 0.0f ? aspect : 1.0f), 0.0f, 0.0f, 0.0f};
    out.columns[1] = Vec4{0.0f, -focal, 0.0f, 0.0f};
    out.columns[2] = Vec4{0.0f, 0.0f, far_plane / (near_plane - far_plane), -1.0f};
    out.columns[3] = Vec4{0.0f, 0.0f, (near_plane * far_plane) / (near_plane - far_plane), 0.0f};
    return out;
}

// The inverse of a column-major 4x4, by cofactors. The engine's `Projection::inverse()` did
// this for the game; V1 has no matrix type, so it is written once here.
Mat4 inverse_of(const Mat4& m) {
    const float* a = &m.columns[0].x;
    // Column-major: a[c * 4 + r] is row r of column c.
    const auto at = [a](int row, int column) { return a[column * 4 + row]; };
    float inv[16];
    inv[0] = at(1, 1) * at(2, 2) * at(3, 3) - at(1, 1) * at(2, 3) * at(3, 2) -
             at(2, 1) * at(1, 2) * at(3, 3) + at(2, 1) * at(1, 3) * at(3, 2) +
             at(3, 1) * at(1, 2) * at(2, 3) - at(3, 1) * at(1, 3) * at(2, 2);
    inv[4] = -at(0, 1) * at(2, 2) * at(3, 3) + at(0, 1) * at(2, 3) * at(3, 2) +
             at(2, 1) * at(0, 2) * at(3, 3) - at(2, 1) * at(0, 3) * at(3, 2) -
             at(3, 1) * at(0, 2) * at(2, 3) + at(3, 1) * at(0, 3) * at(2, 2);
    inv[8] = at(0, 1) * at(1, 2) * at(3, 3) - at(0, 1) * at(1, 3) * at(3, 2) -
             at(1, 1) * at(0, 2) * at(3, 3) + at(1, 1) * at(0, 3) * at(3, 2) +
             at(3, 1) * at(0, 2) * at(1, 3) - at(3, 1) * at(0, 3) * at(1, 2);
    inv[12] = -at(0, 1) * at(1, 2) * at(2, 3) + at(0, 1) * at(1, 3) * at(2, 2) +
              at(1, 1) * at(0, 2) * at(2, 3) - at(1, 1) * at(0, 3) * at(2, 2) -
              at(2, 1) * at(0, 2) * at(1, 3) + at(2, 1) * at(0, 3) * at(1, 2);
    inv[1] = -at(1, 0) * at(2, 2) * at(3, 3) + at(1, 0) * at(2, 3) * at(3, 2) +
             at(2, 0) * at(1, 2) * at(3, 3) - at(2, 0) * at(1, 3) * at(3, 2) -
             at(3, 0) * at(1, 2) * at(2, 3) + at(3, 0) * at(1, 3) * at(2, 2);
    inv[5] = at(0, 0) * at(2, 2) * at(3, 3) - at(0, 0) * at(2, 3) * at(3, 2) -
             at(2, 0) * at(0, 2) * at(3, 3) + at(2, 0) * at(0, 3) * at(3, 2) +
             at(3, 0) * at(0, 2) * at(2, 3) - at(3, 0) * at(0, 3) * at(2, 2);
    inv[9] = -at(0, 0) * at(1, 2) * at(3, 3) + at(0, 0) * at(1, 3) * at(3, 2) +
             at(1, 0) * at(0, 2) * at(3, 3) - at(1, 0) * at(0, 3) * at(3, 2) -
             at(3, 0) * at(0, 2) * at(1, 3) + at(3, 0) * at(0, 3) * at(1, 2);
    inv[13] = at(0, 0) * at(1, 2) * at(2, 3) - at(0, 0) * at(1, 3) * at(2, 2) -
              at(1, 0) * at(0, 2) * at(2, 3) + at(1, 0) * at(0, 3) * at(2, 2) +
              at(2, 0) * at(0, 2) * at(1, 3) - at(2, 0) * at(0, 3) * at(1, 2);
    inv[2] = at(1, 0) * at(2, 1) * at(3, 3) - at(1, 0) * at(2, 3) * at(3, 1) -
             at(2, 0) * at(1, 1) * at(3, 3) + at(2, 0) * at(1, 3) * at(3, 1) +
             at(3, 0) * at(1, 1) * at(2, 3) - at(3, 0) * at(1, 3) * at(2, 1);
    inv[6] = -at(0, 0) * at(2, 1) * at(3, 3) + at(0, 0) * at(2, 3) * at(3, 1) +
             at(2, 0) * at(0, 1) * at(3, 3) - at(2, 0) * at(0, 3) * at(3, 1) -
             at(3, 0) * at(0, 1) * at(2, 3) + at(3, 0) * at(0, 3) * at(2, 1);
    inv[10] = at(0, 0) * at(1, 1) * at(3, 3) - at(0, 0) * at(1, 3) * at(3, 1) -
              at(1, 0) * at(0, 1) * at(3, 3) + at(1, 0) * at(0, 3) * at(3, 1) +
              at(3, 0) * at(0, 1) * at(1, 3) - at(3, 0) * at(0, 3) * at(1, 1);
    inv[14] = -at(0, 0) * at(1, 1) * at(2, 3) + at(0, 0) * at(1, 3) * at(2, 1) +
              at(1, 0) * at(0, 1) * at(2, 3) - at(1, 0) * at(0, 3) * at(2, 1) -
              at(2, 0) * at(0, 1) * at(1, 3) + at(2, 0) * at(0, 3) * at(1, 1);
    inv[3] = -at(1, 0) * at(2, 1) * at(3, 2) + at(1, 0) * at(2, 2) * at(3, 1) +
             at(2, 0) * at(1, 1) * at(3, 2) - at(2, 0) * at(1, 2) * at(3, 1) -
             at(3, 0) * at(1, 1) * at(2, 2) + at(3, 0) * at(1, 2) * at(2, 1);
    inv[7] = at(0, 0) * at(2, 1) * at(3, 2) - at(0, 0) * at(2, 2) * at(3, 1) -
             at(2, 0) * at(0, 1) * at(3, 2) + at(2, 0) * at(0, 2) * at(3, 1) +
             at(3, 0) * at(0, 1) * at(2, 2) - at(3, 0) * at(0, 2) * at(2, 1);
    inv[11] = -at(0, 0) * at(1, 1) * at(3, 2) + at(0, 0) * at(1, 2) * at(3, 1) +
              at(1, 0) * at(0, 1) * at(3, 2) - at(1, 0) * at(0, 2) * at(3, 1) -
              at(3, 0) * at(0, 1) * at(1, 2) + at(3, 0) * at(0, 2) * at(1, 1);
    inv[15] = at(0, 0) * at(1, 1) * at(2, 2) - at(0, 0) * at(1, 2) * at(2, 1) -
              at(1, 0) * at(0, 1) * at(2, 2) + at(1, 0) * at(0, 2) * at(2, 1) +
              at(2, 0) * at(0, 1) * at(1, 2) - at(2, 0) * at(0, 2) * at(1, 1);

    const float determinant = at(0, 0) * inv[0] + at(0, 1) * inv[1] + at(0, 2) * inv[2] +
                              at(0, 3) * inv[3];
    Mat4 out{};
    if (std::fabs(determinant) < 1e-12f) {
        return out;  // a singular matrix has no inverse; the caller's check will say so
    }
    const float scale = 1.0f / determinant;
    for (int i = 0; i < 16; ++i) {
        (&out.columns[0].x)[i] = inv[i] * scale;
    }
    return out;
}

} // namespace

VoxelEngine::FarHoleCamera far_hole_camera(const Camera& camera, VkExtent2D extent) {
    VoxelEngine::FarHoleCamera out;
    float forward[3];
    float right[3];
    float up[3];
    camera_basis(camera, forward, right, up);
    out.eye = farlands::Vec3{camera.x, camera.y, camera.z};
    out.origin = out.eye;
    // Camera space -> world: x is right, y is up, z is backwards (the engine's -Z forward).
    out.basis = farlands::Mat3{farlands::Vec3{right[0], right[1], right[2]},
                               farlands::Vec3{up[0], up[1], up[2]},
                               farlands::Vec3{-forward[0], -forward[1], -forward[2]}};
    // World -> camera space: the transpose, because the basis is orthonormal.
    out.view_basis = out.basis.transposed();
    out.view_origin = -out.view_basis.xform(out.eye);
    const float aspect = extent.height > 0
                             ? static_cast<float>(extent.width) / static_cast<float>(extent.height)
                             : 1.0f;
    out.projection = projection_of(camera, aspect);
    out.projection_inverse = inverse_of(out.projection);
    out.orthogonal = false;
    out.viewport = farlands::Vec2{static_cast<float>(extent.width),
                                  static_cast<float>(extent.height)};
    return out;
}

} // namespace detail
} // namespace vk1
