#ifndef FARLANDS_VK_PLAYER_BODY_SKIN_HPP
#define FARLANDS_VK_PLAYER_BODY_SKIN_HPP

// -----------------------------------------------------------------------------
// The third-person body's skin atlas: every face of every box, from the 64x64 PNG.
//
// `src/core/skin_pixels.hpp` carries the FRONT face of each part and says why ("V1 draws the
// body's boxes, so the front of each part is the one it can use"). That was true while the body
// was one colour a box. The body draws all six faces of each box now, so this is the rest of the
// classic layout: the top, bottom, back and both sides of the head, the torso and each arm and
// leg, at the texels the game's own skin reader uses.
//
// One rectangle a face, one mean colour a face: the overlay's pipeline takes ONE COLOUR a
// triangle, not a texture and a uv, so a face cannot be sampled per pixel. Its mean is the same
// arithmetic `farlands::skin::palette_of` already does per part, applied a face at a time, and
// it is what makes the head's face darker than its crown instead of the whole head one tan.
//
// The atlas is laid out for the WEARER: the "right arm" island is the wearer's right hand, which
// is the model's +X side (the body faces -Z, so cross(forward, up) is +X there). The model's node
// order names both legs "leg" and both arms "arm", so the index is the only thing that tells them
// apart, and the two sides take different islands.
// -----------------------------------------------------------------------------

#include "core/skin_manager.hpp"

#include <array>
#include <cstdint>

namespace vk1 {
namespace detail {

// One part's six faces, in the order `vk_player_body.cpp` builds them: top, bottom, front (-Z,
// the side the body looks along), back (+Z), right (+X), left (-X).
struct PartSkin {
    float face[6][3] = {};
    // False where the atlas had no painted texel for that face, so the palette's colour was used.
    bool from_atlas[6] = {};
    // The skin island of each face, normalised to 0..1, in the body's quad corner order
    // (bottom-left, bottom-right, top-right, top-left). Only read when `from_atlas`.
    float uv[6][4][2] = {};
    // The texture a face reads: 0 the skin array, 1 the block array, 2 a plain colour.
    int layer[6] = {};
    int source[6] = {};
};

// `part` is the model's own node index (`src/render/player_model.hpp`): 0 left leg, 1 right leg,
// 2 torso, 3 left arm, 4 right arm, 5 head. An image that is empty, smaller than the layout, or
// unpainted on a face leaves that face on `fallback` (source 2, no uv).
void body_part_skin(const farlands::skin::Image& image, int part,
                    const std::array<std::uint8_t, 4>& fallback, PartSkin& out);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_PLAYER_BODY_SKIN_HPP
