#ifndef FARLANDS_VK_BLOCK_CUBE_HPP
#define FARLANDS_VK_BLOCK_CUBE_HPP

// -----------------------------------------------------------------------------
// The block maker's preview cube, V1's side: the game's `BlockPreview` scene -- a unit cube
// scaled to 12 under a yaw/pitch camera at 70 degrees -- drawn into the page's own quads and
// picked back to a texture coordinate.
//
// The game's cube is `ViewmodelMeshes::build_unit_cube_mesh` scaled by 12: six faces whose UVs
// span 0..1 with texture-top = world-top, so every face shows the same 16x16 picture. V1 draws
// it the way `vk_skin.cpp` draws the body: the camera is projected once, each texel is its own
// quad, far faces first. The shading is the preview's own two lights plus ambient, per face.
//
// `pick_block_cube` is the paint ray's other half: the pointer's pixel becomes a world ray,
// slab-tested against the cube, and the hit face's UV comes back -- the game's
// `local_uv_from_mouse` triangle raycast reduced to the same answer, because a cube face's UV
// is affine in its position.
// -----------------------------------------------------------------------------

#include "src/client/ui/vk_ui.hpp"

#include "core/skin_pixels.hpp"

#include <cstdint>

namespace vk1 {
namespace detail {

// The game's own camera numbers (`block_preview.hpp`/`block_preview.cpp`): yaw -35, pitch 14,
// 37 units back at start, zoom clamped to 12..40, the cube a unit mesh scaled to 12.
inline constexpr float kCubeHalf = 6.0f;      // the scaled cube's half extent, world units
inline constexpr float kCubeTexels = 16.0f;   // BlockManager's atlas is 16x16
inline constexpr float kCubeFovDeg = 70.0f;

struct BlockCubeView {
    float yaw = -35.0f;    // degrees, the game's starting orbit
    float pitch = 14.0f;
    float dist = 37.0f;
    float cx = 0.0f;       // the box's centre, in pixels
    float cy = 0.0f;
    float viewport_h = 400.0f;  // the game's SubViewport is 400x400 (square)
    // The SubViewportContainer's stretch keeps the square viewport's aspect: the 400x400
    // image fits the page's 400x360 control at 0.9 on BOTH axes, centred -- measured off the
    // game's own render, a uniform fit, not a vertical squash.
    float fit = 1.0f;
    bool gallery_rig = false;   // the card's environment, not the preview's bare lights
};

struct BlockCubeCamera {
    float pos[3] = {};
    float right[3] = {};
    float up[3] = {};
    float fwd[3] = {};     // the view direction, target - camera, normalised
    float focal = 1.0f;    // pixels per world unit at depth 1
    float cx = 0.0f;
    float cy = 0.0f;
    // The SubViewportContainer's aspect-preserving fit (0.9 on the page's 400x360 control):
    // both axes scale toward the centre by the same factor.
    float fit = 1.0f;
    // Which light rig shades the faces: 0 the preview's (sun 1.4 + fill 0.5, no ambient),
    // 1 the gallery card's (ambient 0.45 + sun 1.35, the env's own numbers).
    int shade_rig = 0;
};

[[nodiscard]] BlockCubeCamera block_cube_camera(const BlockCubeView& view);

// One world point on the screen. False-equivalent is the caller's depth test: `depth` is the
// distance along the view axis, larger is nearer the camera plane... it is the view-space z,
// larger is FARTHER (standard pinhole), and faces sort on it.
struct BlockCubePoint {
    float x = 0.0f;
    float y = 0.0f;
    float depth = 0.0f;
};

[[nodiscard]] BlockCubePoint block_cube_project(const BlockCubeCamera& camera, float px,
                                                float py, float pz);

// The pointer's ray onto the texture: the pixel becomes a world ray through the same camera,
// slab-tested against the cube. `out_u`/`out_v` are 0..1 across the face's texture, the game's
// `local_uv_from_mouse` answer. False on empty space or a point behind the cube.
[[nodiscard]] bool pick_block_cube(const BlockCubeCamera& camera, float px, float py,
                                   float& out_u, float& out_v);

// The lit cube: every visible face's texels as shaded quads, far faces first, `uv_grid` the
// page's UV overlay (each texel pulled in so the gaps read as wire). `image` is the 16x16
// (or whatever size) clean texture; alpha is the texel's own.
void draw_block_cube(UiRenderer& ui, const farlands::skin::Image& image,
                     const BlockCubeCamera& camera, bool uv_grid = false);

// The gallery card's own camera: the game's `make_block_gallery_view` numbers -- fov 70,
// pitch 12, yaw -40 plus the spin, 33 units back -- in a `size`-pixel square whose vertical
// axis is not squashed.
[[nodiscard]] BlockCubeCamera block_cube_card_camera(float cx, float cy, float size,
                                                     float yaw_deg);

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_BLOCK_CUBE_HPP
