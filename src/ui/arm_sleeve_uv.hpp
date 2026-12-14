#ifndef FARLANDS_UI_ARM_SLEEVE_UV_HPP
#define FARLANDS_UI_ARM_SLEEVE_UV_HPP

// -----------------------------------------------------------------------------
// The first-person arm's sleeve: which island of the 64x64 skin each face of the arm's
// box reads, and the way the game turns them.
//
// The game's arm is `player.glb`'s arm limb with `_flip_arm_mesh_uvs`
// (`src/godot_bindings/viewmodel_arm.cpp`) over its own uv: a side face's V is mirrored
// about the sleeve (`uv.y = 52/64 - uv.y`, the sleeve strip being texels 20..32, so the
// mirror stays inside the island), and the top and bottom faces take each other's uv
// (the glb authored both ends the wrong way up, and the game swaps the two).
//
// The islands are the slim RIGHT arm's -- the main hand's -- the same six the third-person
// body's arm samples (`vk_player_body_skin.cpp`, part 4): top 3x4, bottom 3x4, front and
// back 3x12, right and left 4x12.
//
// The box is the hand's frame, where the limb's length runs along Z (the body's Y, so the
// arm turns a quarter turn about X). The faces are numbered in the order
// `vk_viewmodel_cube.cpp` builds them: +X, -X, +Y, -Y, +Z, -Z. `face_uv` answers the
// island's u0, v0 (top-left) and u1, v1 (bottom-right) in atlas uv, with the V already
// mirrored where the game mirrors it and the end faces already swapped.
// -----------------------------------------------------------------------------

#include "core/skin_pixels.hpp"

namespace farlands {
namespace ui {
namespace arm_sleeve {

struct FaceUv {
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
};

// One face: its island in the 64-wide layout, and whether the V is mirrored inside it.
struct Face {
    farlands::skin::Rect rect;
    bool flip_v = false;
};

// The hand's box, face by face: +X, -X, +Y, -Y, +Z, -Z.
[[nodiscard]] inline Face sleeve_face(int index) noexcept {
    using farlands::skin::Rect;
    // The right arm's islands, in the body's own order: top, bottom, front, back, right, left.
    constexpr Rect kTop{44, 16, 3, 4};
    constexpr Rect kBottom{47, 16, 3, 4};
    constexpr Rect kFront{44, 20, 3, 12};
    constexpr Rect kBack{51, 20, 3, 12};
    constexpr Rect kRight{40, 20, 4, 12};
    constexpr Rect kLeft{47, 20, 4, 12};
    switch (index) {
        case 0: return Face{kRight, true};    // +X, the arm's right side
        case 1: return Face{kLeft, true};     // -X, its left side
        case 2: return Face{kFront, true};    // +Y, its front (the body's -Z after the turn)
        case 3: return Face{kBack, true};     // -Y, its back
        case 4: return Face{kBottom, false};  // +Z, the shoulder end: the ends swap their uv
        default: return Face{kTop, false};    // -Z, the hand end
    }
}

// The face's atlas uv for a skin of `atlas_size` texels a side: 64, or an HD multiple, which
// the core's `scaled` stretches the islands for the way it does for the body.
[[nodiscard]] inline FaceUv face_uv(int index, int atlas_size) noexcept {
    const Face face = sleeve_face(index);
    const int side = atlas_size > 0 ? atlas_size : farlands::skin::kLayoutSize;
    const farlands::skin::Rect rect = farlands::skin::scaled(face.rect, side);
    const float inv = 1.0f / static_cast<float>(side);
    FaceUv out;
    out.u0 = static_cast<float>(rect.x) * inv;
    out.v0 = static_cast<float>(rect.y) * inv;
    out.u1 = static_cast<float>(rect.x + rect.w) * inv;
    out.v1 = static_cast<float>(rect.y + rect.h) * inv;
    if (face.flip_v) {
        const float top = out.v0;
        out.v0 = out.v1;
        out.v1 = top;
    }
    return out;
}

} // namespace arm_sleeve
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_ARM_SLEEVE_UV_HPP
