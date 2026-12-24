#ifndef FARLANDS_VK_OVERLAY_MARKS_HPP
#define FARLANDS_VK_OVERLAY_MARKS_HPP

// What `vk_overlay_marks.cpp` keeps between calls: the frame the reticle sits on, which its
// contrast rule reads. The game's `crosshair_contrast.gdshader` reads the screen behind every
// fragment of the mark, so V1 keeps a block of the frame and picks the pixel under each mark
// pixel -- the same rule, pixel for pixel.
//
// The reticle is a list of screen rectangles that the HUD's batch draws first in its frame, so
// it is over the world and under every screen. A mark's colour changes pixel by pixel, so they
// are 1x1 rectangles and there are as many as the mark has pixels.

#include "core/base_types.hpp"
#include <vulkan/vulkan.h>

#include <cstdint>

namespace vk1 {

struct OverlaySettings;

namespace detail {
class UiRenderer;
} // namespace detail

// The aimed block's average colour, 0..1 per channel: the fallback for a mark pixel the frame's
// block does not cover. Called by the frame loop when the aim changes.
void set_crosshair_background(float r, float g, float b);

// The block of the frame the next reticle reads: the scene image's bytes as last frame copied
// them, and where they sit on the screen. Called once a frame.
void set_crosshair_frame(const uint8_t* bytes, int32_t width, int32_t height, int32_t origin_x,
                         int32_t origin_y, bool rgba_order);

// The reticle, built for this frame's pixel extent: each mark pixel takes the contrast its own
// background asks for. Drawn by `flush_crosshair_marks`, which the HUD calls in its frame.
void build_crosshair_marks(const OverlaySettings& settings, VkExtent2D extent);

// Adds the pixels built above to the frame's UI batch, and clears them.
void flush_crosshair_marks(detail::UiRenderer& ui);

// The luminance the rule uses, exposed so a test does not repeat the weights.
[[nodiscard]] float crosshair_background_luminance();

} // namespace vk1

#endif // FARLANDS_VK_OVERLAY_MARKS_HPP
