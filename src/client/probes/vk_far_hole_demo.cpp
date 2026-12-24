// `--far-hole-demo`: see vk_far_hole_camera.hpp. The projection built for a known pose,
// multiplied by its inverse and a point taken back through both; no window and no GPU.

#include "src/client/render/vk_far_hole_camera.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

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
