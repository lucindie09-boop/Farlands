// The hand's cube, moved verbatim out of `vk_viewmodel.cpp` at the 500-line cap.

#include "src/client/player/vk_viewmodel_internal.hpp"

#include "ui/arm_sleeve_uv.hpp"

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

void build_sprite(float* out) {
    // A flat quad with a little depth: an item is a picture, not a box. Every face is a side
    // face, so the fragment stage picks the single layer the caller pushes.
    struct Face {
        float normal[3];
        float corners[4][3];
        float uv[4][2];
    };
    constexpr float kHalf = 0.5f;
    constexpr float kThin = 0.03f;
    const Face faces[6] = {
        {{0, 0, 1},
         {{-kHalf, -kHalf, kThin}, {kHalf, -kHalf, kThin}, {kHalf, kHalf, kThin},
          {-kHalf, kHalf, kThin}},
         {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
        {{0, 0, -1},
         {{kHalf, -kHalf, -kThin}, {-kHalf, -kHalf, -kThin}, {-kHalf, kHalf, -kThin},
          {kHalf, kHalf, -kThin}},
         {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
        {{1, 0, 0},
         {{kHalf, -kHalf, -kThin}, {kHalf, -kHalf, kThin}, {kHalf, kHalf, kThin},
          {kHalf, kHalf, -kThin}},
         {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
        {{-1, 0, 0},
         {{-kHalf, -kHalf, kThin}, {-kHalf, -kHalf, -kThin}, {-kHalf, kHalf, -kThin},
          {-kHalf, kHalf, kThin}},
         {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
        {{0, 1, 0},
         {{-kHalf, kHalf, kThin}, {kHalf, kHalf, kThin}, {kHalf, kHalf, -kThin},
          {-kHalf, kHalf, -kThin}},
         {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
        {{0, -1, 0},
         {{-kHalf, -kHalf, -kThin}, {kHalf, -kHalf, -kThin}, {kHalf, -kHalf, kThin},
          {-kHalf, -kHalf, kThin}},
         {{0, 1}, {1, 1}, {1, 0}, {0, 0}}},
    };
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
            out[at++] = face.uv[index][0];
            out[at++] = face.uv[index][1];
            out[at++] = 2.0f;
        }
    }
}

void build_arm(float* out, int atlas_size) {
    // The cube's box face for face -- the same corners, so the arm's proportions come from
    // the caller's model matrix -- with each face's uv its sleeve island in the skin atlas
    // (`ui/arm_sleeve_uv.hpp`) instead of the block array's 0..1 square. `face` stays 2: the
    // skin branch of the fragment stage picks the texture by the push constants, not by it.
    struct Face {
        float normal[3];
        float corners[4][3];
    };
    const Face faces[6] = {
        {{1, 0, 0}, {{0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, -0.5f}}},
        {{-1, 0, 0}, {{-0.5f, -0.5f, 0.5f}, {-0.5f, -0.5f, -0.5f}, {-0.5f, 0.5f, -0.5f}, {-0.5f, 0.5f, 0.5f}}},
        {{0, 1, 0}, {{-0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, -0.5f}, {-0.5f, 0.5f, -0.5f}}},
        {{0, -1, 0}, {{-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, 0.5f}, {-0.5f, -0.5f, 0.5f}}},
        {{0, 0, 1}, {{-0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, 0.5f}, {0.5f, 0.5f, 0.5f}, {-0.5f, 0.5f, 0.5f}}},
        {{0, 0, -1}, {{0.5f, -0.5f, -0.5f}, {-0.5f, -0.5f, -0.5f}, {-0.5f, 0.5f, -0.5f}, {0.5f, 0.5f, -0.5f}}},
    };
    // The same corner-to-uv pairing `build_cube` uses: corner 0 is the face's bottom-left.
    const int order[6] = {0, 1, 2, 0, 2, 3};
    const bool left[4] = {true, false, false, true};
    const bool bottom[4] = {true, true, false, false};
    int at = 0;
    for (int f = 0; f < 6; ++f) {
        const farlands::ui::arm_sleeve::FaceUv face =
            farlands::ui::arm_sleeve::face_uv(f, atlas_size);
        for (int index : order) {
            out[at++] = faces[f].corners[index][0];
            out[at++] = faces[f].corners[index][1];
            out[at++] = faces[f].corners[index][2];
            out[at++] = faces[f].normal[0];
            out[at++] = faces[f].normal[1];
            out[at++] = faces[f].normal[2];
            out[at++] = left[index] ? face.u0 : face.u1;
            out[at++] = bottom[index] ? face.v1 : face.v0;
            out[at++] = 2.0f;
        }
    }
}

} // namespace viewmodel
} // namespace detail
} // namespace vk1
