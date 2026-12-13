#ifndef FARLANDS_VK_BLOCK_ICON_HPP
#define FARLANDS_VK_BLOCK_ICON_HPP

// -----------------------------------------------------------------------------
// A block drawn as a picture: the game's own icon (`godot_bindings/block_icon_renderer.cpp`)
// is an orthographic look at the block from 45 degrees round and 30 up, three faces showing,
// lit by one key and one fill over a flat ambient. The game renders each icon to a texture
// once; here the same three faces are quads in the UI batch, sampled from the block array.
//
// This lived in `vk_hud_icon.cpp` until the maker's gallery needed the same cube: two
// projections at two sizes drift, so the geometry is here and both callers read it. The
// HUD's entry point stays `add_iso_icon` (`vk_hud_internal.hpp`), which forwards to this.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_ui.hpp"

#include "core/block_types.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace vk1::detail::block_icon {

namespace {

// The camera's screen axes in block space, and how many blocks its square view spans.
constexpr float kRight[3] = {0.70710678f, 0.0f, -0.70710678f};
constexpr float kUp[3] = {-0.35355339f, 0.86602540f, -0.35355339f};
constexpr float kViewBlocks = 1.75f;

// What the game's two lights and ambient make of a face, in linear light:
// `albedo * gain + sheen`. Read off the game's own rig rendering flat cubes.
struct FaceLight {
    float gain;
    float sheen;
};
constexpr FaceLight kTop{1.36f, 0.0175f};
constexpr FaceLight kLeft{1.175f, 0.0145f};
constexpr FaceLight kRightSide{0.451f, 0.0055f};
// A shaped block's left face carries the opposite normal in the game's mesh, so only the
// ambient and the fill light reach it.
constexpr FaceLight kShapedLeft{0.49f, 0.017f};

// One face as four corners (bit 0: max x, bit 1: max y, bit 2: max z) in the order of the
// UVs top-left, top-right, bottom-right, bottom-left, which is clockwise on screen.
struct Face {
    int corners[4];
};
constexpr Face kTopFace{{2, 6, 7, 3}};     // u runs toward +z, v toward -x
constexpr Face kLeftFace{{6, 7, 5, 4}};    // +z
constexpr Face kRightFace{{7, 3, 1, 5}};   // +x

}  // namespace

// The block filling a `size` square at x, y, turned `angle` radians about its middle. `alpha`
// is the icon's own, so a faded row can draw a faint one.
inline void add_block_icon(UiRenderer& ui, float x, float y, float size,
                           const VoxelEngine::BlockType& type, uint8_t alpha = 255,
                           float angle = 0.0f) {
    const float turn_cos = std::cos(angle);
    const float turn_sin = std::sin(angle);
    const bool shaped = !type.selection_boxes.empty() && !type.is_full_cube();

    std::vector<VoxelEngine::BlockAABB> boxes;
    if (shaped) {
        boxes = type.selection_boxes;
    } else {
        VoxelEngine::BlockAABB cube{};
        for (int axis = 0; axis < 3; ++axis) {
            cube.min[axis] = 0.0f;
            cube.max[axis] = 1.0f;
        }
        boxes.push_back(cube);
    }
    // The mesh is centred on its own bounds and then stands at the cell's far corner from the
    // camera's aim, as the game's batch places it.
    float low[3] = {1.0f, 1.0f, 1.0f};
    float high[3] = {0.0f, 0.0f, 0.0f};
    for (const VoxelEngine::BlockAABB& box : boxes) {
        for (int axis = 0; axis < 3; ++axis) {
            low[axis] = std::min(low[axis], box.min[axis]);
            high[axis] = std::max(high[axis], box.max[axis]);
        }
    }
    // No depth buffer: the far boxes first.
    std::sort(boxes.begin(), boxes.end(),
              [](const VoxelEngine::BlockAABB& a, const VoxelEngine::BlockAABB& b) {
                  return a.min[0] + a.max[0] + a.min[1] + a.max[1] + a.min[2] + a.max[2] <
                         b.min[0] + b.max[0] + b.min[1] + b.max[1] + b.min[2] + b.max[2];
              });

    for (const VoxelEngine::BlockAABB& box : boxes) {
        const auto face = [&](const Face& shape, int index, const FaceLight& light) {
            // A shaped block wears one texture; a cube wears one a face and skips hidden ones.
            if (!shaped && !type.visible_faces[static_cast<std::size_t>(index)]) return;
            const int layer = type.texture_indices[static_cast<std::size_t>(shaped ? 0 : index)];
            float corners[4][2];
            for (int i = 0; i < 4; ++i) {
                const int c = shape.corners[i];
                const float p[3] = {(c & 1) ? box.max[0] : box.min[0],
                                    (c & 2) ? box.max[1] : box.min[1],
                                    (c & 4) ? box.max[2] : box.min[2]};
                float right = 0.0f;
                float up = 0.0f;
                for (int axis = 0; axis < 3; ++axis) {
                    const float q = p[axis] - (low[axis] + high[axis]) * 0.5f + 0.5f;
                    right += q * kRight[axis];
                    up += q * kUp[axis];
                }
                const float dx = right / kViewBlocks * size;
                const float dy = -up / kViewBlocks * size;
                corners[i][0] = x + size * 0.5f + dx * turn_cos - dy * turn_sin;
                corners[i][1] = y + size * 0.5f + dx * turn_sin + dy * turn_cos;
            }
            ui.add_lit_face(corners, static_cast<uint8_t>(layer), light.gain, light.sheen, alpha);
        };
        face(kLeftFace, 4, shaped ? kShapedLeft : kLeft);
        face(kRightFace, 0, kRightSide);
        face(kTopFace, 2, kTop);
    }
}

}  // namespace vk1::detail::block_icon

#endif  // FARLANDS_VK_BLOCK_ICON_HPP
