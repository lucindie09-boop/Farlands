#ifndef FARLANDS_VK_HUD_INVENTORY_EFFECTS_HPP
#define FARLANDS_VK_HUD_INVENTORY_EFFECTS_HPP

// The inventory screen's two soft marks, as rings of quads: its edge vignette and the panel's
// drop shadow.
//
// Both are fragment shaders in the game (`inventory_vignette.gdshader`,
// `inventory_shadow.gdshader`) and the HUD's batch draws flat, single-coloured quads, so each
// falloff is cut into thin rings whose colour is the shader's alpha at that ring's own
// distance. The rings are flat on the one axis each falloff changes along -- the radius for the
// vignette, the distance to the panel's box for the shadow -- so the steps are in the alpha
// only, at about a level of 255 a step, which is what the shaders' own 8-bit output does.
//
// The numbers and the alpha functions are `src/ui/inventory_effects.hpp`'s.

#include "tools/vk/vk_ui.hpp"

#include <vulkan/vulkan.h>

namespace vk1 {
namespace detail {

// The vignette over the whole frame, from the start of the shader's band to past the corners.
void add_inventory_vignette(UiRenderer& ui, VkExtent2D extent);

// The halo behind the panel: `panel_*` is its rect in pixels and `scale` the screen's scale, so
// the blur and the drop are the game's units made pixels.
void add_inventory_shadow(UiRenderer& ui, float panel_x, float panel_y, float panel_w,
                          float panel_h, float scale);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_HUD_INVENTORY_EFFECTS_HPP
