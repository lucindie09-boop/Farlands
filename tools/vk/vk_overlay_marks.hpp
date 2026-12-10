#ifndef FARLANDS_VK_OVERLAY_MARKS_HPP
#define FARLANDS_VK_OVERLAY_MARKS_HPP

// What `vk_overlay_marks.cpp` keeps between calls: the colour the reticle sits on, which
// its contrast rule reads. The game's `crosshair_contrast.gdshader` samples the frame; V1
// has no back buffer in the HUD pass, so the aim's own block colour is the sample, and the
// reticle is drawn in the one of black and white that reads on it.

#include "core/base_types.hpp"

namespace vk1 {

// The aimed block's average colour, 0..1 per channel. Called by the frame loop when the
// aim changes; the reticle reads it the next time it is drawn.
void set_crosshair_background(float r, float g, float b);

// Black on a light background, white on a dark one: the contrast the shader makes.
[[nodiscard]] farlands::Color crosshair_contrast_colour();

// The luminance the rule uses, exposed so a test does not repeat the weights.
[[nodiscard]] float crosshair_background_luminance();

} // namespace vk1

#endif // FARLANDS_VK_OVERLAY_MARKS_HPP
