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
// world-space triangle. What that triangle is coloured with is the whole of the remaining
// question, and the first answer -- the frame's raw fog colour -- was wrong twice over: the far
// tier tone-maps its fog with ACES and writes it into an sRGB view (so the byte it lands on is the
// ENCODED value), while the overlay's input is a screen colour already. The band therefore read
// darker and bluer than the tiles it stands beside, which is why it was opt-in. The fill now
// writes the far tier's own byte, `far_hole_fill_colour`, so the seam where the terrain stops
// reads as distance, not as a different surface. The two shaders and the arithmetic are laid out
// in `vk_far_hole_pass.cpp`.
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

// The colour the fill paints, in the byte space the overlay writes: the far tier's fog constant
// through its own ACES tonemap and the sRGB curve the scene view encodes with. Exposed so the rule
// can be read and checked without a frame (a demo can print it with no window and no GPU).
void far_hole_fill_colour(float out_rgb[3]);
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
