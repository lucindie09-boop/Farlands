// The item drops' icons, drawn in the HUD's own batch.
//
// A drop is a billboard: one quad of the block's atlas layer, sized by the projection's own
// scale at its distance. That is a flat billboard rather than a rotating cube -- V1 has no per-item mesh
// pipeline -- so it is drawn through the UI pass, where a block icon is already a quad, and
// the frame still costs one draw call for everything over the world.

#include "src/client/app/vk_hud.hpp"

#include "engine/item_drops.hpp"

namespace vk1 {
namespace detail {

void Hud::draw_drops(const ItemDrops& drops, VkExtent2D extent, const float view_projection[16],
                     const VoxelEngine::ChunkMap* world) {
    drops.draw(ui_, extent, view_projection, world);
}

} // namespace detail
} // namespace vk1
