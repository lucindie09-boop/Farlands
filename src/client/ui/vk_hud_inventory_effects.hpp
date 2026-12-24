#ifndef FARLANDS_VK_HUD_INVENTORY_EFFECTS_HPP
#define FARLANDS_VK_HUD_INVENTORY_EFFECTS_HPP

// The screens' soft marks, as bands of quads: the edge vignette both the pack and the settings
// page lay over their scrim, and the pack's panel shadow.
//
// Both are fragment shaders in the game (`inventory_vignette.gdshader`,
// `inventory_shadow.gdshader`) and the HUD's batch draws flat quads, so each falloff is cut into
// thin bands whose corners carry the shader's alpha at that band's own two edges: the batch
// blends them, so a band is a piece of the ramp rather than a step in it. The bands lie flat on
// the one axis each falloff changes along -- the radius for the vignette, the distance to the
// panel's box for the shadow -- so the curve is the shader's to within a level of 255.
//
// The numbers and the alpha functions are `src/ui/inventory_effects.hpp`'s. The batch holds 4096
// quads a frame, which is why the bands carry alpha and there are not thousands of them.

#include "src/client/ui/vk_ui.hpp"

#include <vulkan/vulkan.h>

namespace vk1 {
namespace detail {

// The vignette over the whole frame, from the start of the shader's band to past the corners.
// The inventory screen and the settings page both draw it, over their scrim and under their
// panel.
void add_screen_vignette(UiRenderer& ui, VkExtent2D extent);

// The halo behind the inventory's panel: `panel_*` is its rect in pixels and `scale` the
// screen's scale, so the blur and the drop are the game's units made pixels.
void add_inventory_shadow(UiRenderer& ui, float panel_x, float panel_y, float panel_w,
                          float panel_h, float scale);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_HUD_INVENTORY_EFFECTS_HPP
