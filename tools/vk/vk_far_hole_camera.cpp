#include "tools/vk/vk_far_hole_camera.hpp"

#include <cmath>
#include <cstdio>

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

int run_far_hole_demo() {
    Camera camera;
    camera.x = 0.0f;
    camera.y = 300.0f;
    camera.z = 0.0f;
    camera.pitch = -20.0f * kDegreesToRadians;
    const VkExtent2D extent{1152, 648};
    const VoxelEngine::FarHoleCamera built = far_hole_camera(camera, extent);

    // The product must be the identity: that is what makes the inverse the inverse, and it is
    // the one number the engine used to guarantee.
    const VoxelEngine::Mat4& p = built.projection;
    const VoxelEngine::Mat4& q = built.projection_inverse;
    float worst = 0.0f;
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                const float* pc = &p.columns[k].x;
                const float* qc = &q.columns[column].x;
                sum += pc[row] * qc[k];
            }
            const float expected = row == column ? 1.0f : 0.0f;
            worst = std::max(worst, std::fabs(sum - expected));
        }
    }

    // A point ten blocks ahead, projected and taken back: the round trip is the check a
    // matrix that is merely close would fail.
    const farlands::Vec3 ahead = built.eye - built.basis.z * 10.0f;
    const farlands::Vec3 view = built.view_basis.xform(ahead) + built.view_origin;
    const farlands::Vec4 clip = built.projection.xform(farlands::Vec4{view.x, view.y, view.z, 1.0f});
    const farlands::Vec4 back = built.projection_inverse.xform(clip);
    const float round_trip = std::max(std::fabs(back.x / back.w - view.x),
                                      std::max(std::fabs(back.y / back.w - view.y),
                                               std::fabs(back.z / back.w - view.z)));

    std::printf("[v1] far-hole camera: eye %.2f,%.2f,%.2f, viewport %.0fx%.0f, "
                "projection*inverse within %.2e, round trip within %.2e, "
                "clip %.3f,%.3f,%.3f\n",
                static_cast<double>(built.eye.x), static_cast<double>(built.eye.y),
                static_cast<double>(built.eye.z), static_cast<double>(built.viewport.x),
                static_cast<double>(built.viewport.y), static_cast<double>(worst),
                static_cast<double>(round_trip), static_cast<double>(clip.x / clip.w),
                static_cast<double>(clip.y / clip.w), static_cast<double>(clip.z / clip.w));
    std::fflush(stdout);
    return worst < 1e-4f && round_trip < 1e-3f ? 0 : 1;
}

} // namespace detail
} // namespace vk1
