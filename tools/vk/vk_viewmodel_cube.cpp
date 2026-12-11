// The hand's cube, moved verbatim out of `vk_viewmodel.cpp` at the 500-line cap.

#include "tools/vk/vk_viewmodel_internal.hpp"

namespace vk1 {
namespace detail {
namespace viewmodel {

void build_cube(float* out) {
    // Six faces, two triangles each, counter-clockwise seen from outside. `face` is 0 for
    // +Y, 1 for -Y and 2 for a side, which is the layer the fragment shader picks.
    struct Face {
        float normal[3];
        float corners[4][3];
        float face;
    };
    const Face faces[6] = {
        {{1, 0, 0}, {{0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, -0.5f}}, 2},
        {{-1, 0, 0}, {{-0.5f, -0.5f, 0.5f}, {-0.5f, -0.5f, -0.5f}, {-0.5f, 0.5f, -0.5f}, {-0.5f, 0.5f, 0.5f}}, 2},
        {{0, 1, 0}, {{-0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, -0.5f}, {-0.5f, 0.5f, -0.5f}}, 0},
        {{0, -1, 0}, {{-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, 0.5f}, {-0.5f, -0.5f, 0.5f}}, 1},
        {{0, 0, 1}, {{-0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}, {-0.5f, 0.5f, 0.5f}}, 2},
        {{0, 0, -1}, {{0.5f, -0.5f, -0.5f}, {-0.5f, -0.5f, -0.5f}, {-0.5f, 0.5f, -0.5f}, {0.5f, 0.5f, -0.5f}}, 2},
    };
    const float uv[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    const int order[6] = {0, 1, 2, 0, 2, 3};
    int at = 0;
    for (const Face& face : faces) {
        for (int index : order) {
            out[at++] = face.corners[index][0];
            out[at++] = face.corners[index][1];
            out[at++] = face.corners[index][2];
            out[at++] = face.normal[0];
            out[at++] = face.normal[1];
            out[at++] = face.normal[2];
            out[at++] = uv[index][0];
            out[at++] = uv[index][1];
            out[at++] = face.face;
        }
    }
}

} // namespace viewmodel
} // namespace detail
} // namespace vk1
