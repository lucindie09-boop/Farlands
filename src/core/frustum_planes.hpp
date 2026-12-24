#ifndef FARLANDS_CORE_FRUSTUM_PLANES_HPP
#define FARLANDS_CORE_FRUSTUM_PLANES_HPP

// The maths behind V1's culling, with nothing around it: no engine, no GLFW, no
// window. It lives here rather than next to the tool that uses it because the
// test binary links this and cannot link `src/client` (that pulls in the window
// library), and the plane extraction is exactly the part of a frustum cull that
// goes wrong quietly -- a flipped sign culls the world in front of the camera and
// draws the world behind it, which reads as a rendering bug rather than a matrix
// one. `tests/test_frustum_planes.cpp` pins it.
//
// Column-major throughout, matching GLSL's mat4 and the order both
// `VulkanRenderDevice::set_view_projection` and the chunk pipeline's push
// constant take: element (row r, column c) is m[c * 4 + r].
//
// The projection written here is VULKAN's: Y points down and depth runs 0..1,
// unlike OpenGL's Y-up -1..1. That is why the near plane is row 2 on its own
// rather than OpenGL's `row3 + row2`.

#include <cmath>

namespace farlands {
namespace frustum {

// Same shape as `render::Bounds`, and deliberately not that type: this header is
// arithmetic and the seam's struct is the seam's.
struct Aabb {
    float center[3] = {0.0f, 0.0f, 0.0f};
    float half_extents[3] = {0.0f, 0.0f, 0.0f};
};

// Inside is `a*x + b*y + c*z + d >= 0`, which is the sign Gribb-Hartmann gives.
struct Planes {
    float p[6][4] = {};
};

// out = a * b for two column-major 4x4s.
inline void multiply(float out[16], const float a[16], const float b[16]) {
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) sum += a[k * 4 + r] * b[c * 4 + k];
            out[c * 4 + r] = sum;
        }
    }
}

// Vulkan's perspective, the same numbers vk_camera.cpp renders with: Y negated,
// depth 0..1, and the near/far terms in the 0..1 form.
inline void perspective(float out[16], float fov_y_radians, float aspect,
                        float near_plane, float far_plane) {
    const float focal = 1.0f / std::tan(fov_y_radians * 0.5f);
    for (int i = 0; i < 16; ++i) out[i] = 0.0f;
    out[0] = focal / (aspect > 0.0f ? aspect : 1.0f);
    out[5] = -focal; // the Vulkan Y flip
    out[10] = far_plane / (near_plane - far_plane);
    out[11] = -1.0f;
    out[14] = (near_plane * far_plane) / (near_plane - far_plane);
}

// Extracts left, right, bottom, top, near, far from a view-projection.
inline void extract(const float view_projection[16], Planes& out) {
    float r[4][4];
    for (int i = 0; i < 4; ++i) {
        r[i][0] = view_projection[i];
        r[i][1] = view_projection[4 + i];
        r[i][2] = view_projection[8 + i];
        r[i][3] = view_projection[12 + i];
    }
    // Gribb-Hartmann: a clip-space condition `w >= x` becomes `row3 - row0 >= 0`
    // once the clip coordinate is written out, and so on around the six sides.
    for (int i = 0; i < 4; ++i) {
        out.p[0][i] = r[3][i] + r[0][i]; // -w <= x
        out.p[1][i] = r[3][i] - r[0][i]; //  x <= w
        out.p[2][i] = r[3][i] + r[1][i]; // -w <= y
        out.p[3][i] = r[3][i] - r[1][i]; //  y <= w
        // Depth 0..1: 0 <= z <= w, so the near plane is `z >= 0` -- row 2 alone.
        out.p[4][i] = r[2][i];
        out.p[5][i] = r[3][i] - r[2][i]; //  z <= w
    }
}

// False only when the box is wholly outside one of the planes. The test uses the
// box's support point -- the corner furthest along the plane's normal -- so a box
// straddling a plane, or one behind the camera, is drawn. That is the safe
// direction to be wrong in: a false "visible" costs a draw call, a false "cull"
// costs a hole in the world.
inline bool visible(const Planes& planes, const Aabb& box) {
    for (int i = 0; i < 6; ++i) {
        const float* plane = planes.p[i];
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
} // namespace farlands

#endif // FARLANDS_CORE_FRUSTUM_PLANES_HPP
