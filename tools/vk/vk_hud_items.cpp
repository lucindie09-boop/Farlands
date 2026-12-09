// The item drops' icons, drawn in the HUD's own batch.
//
// A drop is a billboard: one quad of the block's atlas layer, sized by the projection's own
// scale at its distance. That is not the game's rotating cube -- V1 has no per-item mesh
// pipeline -- so it is drawn through the UI pass, where a block icon is already a quad, and
// the frame still costs one draw call for everything over the world.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_mobs.hpp"

#include "tools/vk/vk_items.hpp"

namespace vk1 {
namespace detail {

void Hud::draw_mobs(const Mobs& mobs, VkExtent2D extent, const float view_projection[16]) {
    mobs.draw(ui_, extent, view_projection);
}

void Hud::draw_drops(const ItemDrops& drops, VkExtent2D extent, const float view_projection[16]) {
    drops.draw(ui_, extent, view_projection);
}

} // namespace detail
} // namespace vk1
