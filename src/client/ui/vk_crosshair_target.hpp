#ifndef FARLANDS_VK_CROSSHAIR_TARGET_HPP
#define FARLANDS_VK_CROSSHAIR_TARGET_HPP

// The sample the reticle's contrast rule reads: the aimed block's own average colour.
//
// The game's `crosshair_contrast.gdshader` samples the frame behind the mark. V1's
// HUD pass has no back buffer, so the sample is the block the aim ray hits -- the
// thing the reticle is pointing at -- taken from that block's own texture layer in
// the array `vk_texture.cpp` uploads. The colour therefore changes as the crosshair
// moves from stone to grass to water, which is what the rule is for.
//
// Called by the frame loop when the hit block changes; the marks read it the next
// time they are drawn (`set_crosshair_background`).

#include <cstdint>

namespace vk1 {

// The block's average colour, 0..1 per channel. False when the id is air or the
// textures have not loaded, and the reticle keeps the colour it had.
[[nodiscard]] bool aim_colour(int32_t block_id, float rgb[3]);

// One line the frame loop makes per frame: it works the colour out only when the
// block under the aim changed, hands it to the marks, and says the change once so a
// headless run can quote it.
void update_crosshair_target(int32_t block_id);

} // namespace vk1

#endif // FARLANDS_VK_CROSSHAIR_TARGET_HPP
