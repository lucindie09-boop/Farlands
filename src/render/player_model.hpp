#ifndef FARLANDS_RENDER_PLAYER_MODEL_HPP
#define FARLANDS_RENDER_PLAYER_MODEL_HPP

// GENERATED FILE -- do not edit.
//
// Written by `py -3 tools/bake_player_model.py` from `assets/models/player.glb`. Run
// that tool again after the model changes; a hand edit here is lost on the next run.
//
// What the file holds, in the file's own units and in blocks: six nodes, one box each,
// 17.78 units to the block, so the body is 1.8 blocks tall
// (1.8 at the head's top, 0.0 at the feet). There are no skins, no animations
// and no images in the glb: the game colours these boxes from the body's skin palette, so
// a part's own colour is not in this table.
//
// The index is the node order, which is how a limb is named (the names repeat):
//   0  left leg  node 'leg' pivot (-2, 12, 1.5) units,
//      POSITION accessor 0: (-2, -12, -2) .. (2, 0, 2) units
//   1  right leg node 'leg' pivot (2, 12, 1.5) units,
//      POSITION accessor 4: (-2, -12, -2) .. (2, 0, 2) units
//   2  torso     node 'torso' pivot (0, 18, 0) units,
//      POSITION accessor 8: (-4, -6, -0.5) .. (4, 6, 3.5) units
//   3  left arm  node 'arm' pivot (-5.5, 24, 1.5) units,
//      POSITION accessor 12: (-1.5, -12, -2) .. (1.5, 0, 2) units
//   4  right arm node 'arm' pivot (5.5, 24, 1.5) units,
//      POSITION accessor 16: (-1.5, -12, -2) .. (1.5, 0, 2) units
//   5  head      node 'head' pivot (0, 24, 1.5) units,
//      POSITION accessor 20: (-4, 0, -4) .. (4, 8, 4) units

namespace VoxelEngine {
namespace player_model {

inline constexpr float kUnitsPerBlock = 17.7778f;
inline constexpr int kPartCount = 6;
inline constexpr float kHeightBlocks = 1.8f;

// One part of the body, in blocks and in body-local space: the node's pivot, and the
// box around the mesh as the file's accessor declares it, relative to that pivot.
struct Part {
    const char* name;
    float pivot[3];
    float min[3];
    float max[3];
};

inline constexpr Part kParts[kPartCount] = {
    {"leg", {-0.1125f, 0.675f, 0.084375f}, {-0.1125f, -0.675f, -0.1125f}, {0.1125f, 0.0f, 0.1125f}},
    {"leg", {0.1125f, 0.675f, 0.084375f}, {-0.1125f, -0.675f, -0.1125f}, {0.1125f, 0.0f, 0.1125f}},
    {"torso", {0.0f, 1.0125f, 0.0f}, {-0.225f, -0.3375f, -0.028125f}, {0.225f, 0.3375f, 0.196875f}},
    {"arm", {-0.309375f, 1.35f, 0.084375f}, {-0.084375f, -0.675f, -0.1125f}, {0.084375f, 0.0f, 0.1125f}},
    {"arm", {0.309375f, 1.35f, 0.084375f}, {-0.084375f, -0.675f, -0.1125f}, {0.084375f, 0.0f, 0.1125f}},
    {"head", {0.0f, 1.35f, 0.084375f}, {-0.225f, 0.0f, -0.225f}, {0.225f, 0.45f, 0.225f}},
};

// The centre of a part's box, in the same space: pivot + (min + max) / 2.
[[nodiscard]] inline float centre(int part, int axis) {
    const Part& p = kParts[part];
    return p.pivot[axis] + 0.5f * (p.min[axis] + p.max[axis]);
}

// Half the box's size on one axis: (max - min) / 2.
[[nodiscard]] inline float half(int part, int axis) {
    const Part& p = kParts[part];
    return 0.5f * (p.max[axis] - p.min[axis]);
}

} // namespace player_model
} // namespace VoxelEngine

#endif // FARLANDS_RENDER_PLAYER_MODEL_HPP
