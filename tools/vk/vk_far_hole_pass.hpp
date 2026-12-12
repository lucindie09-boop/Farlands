#ifndef FARLANDS_VK_FAR_HOLE_PASS_HPP
#define FARLANDS_VK_FAR_HOLE_PASS_HPP

// -----------------------------------------------------------------------------
// The far-hole fill: the band where the world's geometry stops short of the far plane.
//
// The game's far tier arrives over a few seconds, and while it is still arriving the horizon
// is a set of holes showing raw sky. Its own answer is to draw the far tier's stand-in quads
// first. V1 has the camera math (`vk_far_hole_camera.*`) and no stand-in geometry, so this is
// the cheapest thing that makes the same *picture*: one world-space quad lying at the far
// plane, hinged at the eye's own height -- the horizon is that line at any distance -- wide
// enough to cross the frustum and as deep as far below it as the quad is far away. Every
// block nearer than the far plane covers it; the pixels it still owns are the hole.
//
// It costs two triangles and no shader of its own: `overlay.frag` already draws a flat
// world-space triangle, and the fill's colour is the frame's own fog colour, which is what a
// surface at the far plane is fogged to. So the seam where the terrain stops reads as
// distance, not as a different surface.
//
// The overlay's pipeline tests depth and writes none, so the fill cannot hide anything: a block
// or a far tile in front of it wins, and the marks added after it (the outline, a mob's parts, the
// reticle) draw over it.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_overlay.hpp"

#include <cstdint>
#include <vulkan/vulkan.h>

namespace vk1 {
namespace detail {

struct Camera;

// The run's own switch, set once from the command line (`vk_options.cpp`): the far field
// turns it on, and `--far-hole` asks for it without the far field.
void set_far_hole_enabled(bool on);
[[nodiscard]] bool far_hole_enabled();

// How many screen rows the fill covers: everything below the horizon line. That row comes from
// the camera's pitch against the field of view, the same angle the projection uses, so the
// printed band is the region the quad actually fills.
[[nodiscard]] int32_t far_hole_rows(VkExtent2D extent, const Camera& camera);

// Adds the quad to `overlay`'s batch. False when the camera cannot place it -- a far plane at or
// behind the eye, or a look straight down, where the horizon has no direction on screen -- so a
// caller reports nothing drawn instead of a fill nobody is looking at.
bool add_far_hole_fill(Overlay& overlay, const Camera& camera, VkExtent2D extent,
                       const float fog_rgb[3]);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_FAR_HOLE_PASS_HPP
