// The HUD's slot icon: the projection itself is `vk_block_icon.hpp`, which the maker's gallery
// reads too, so a card and a hotbar slot show the same cube. This file keeps the HUD's own
// entry point (`add_iso_icon`, declared in `vk_hud_internal.hpp`) so nothing on the HUD side
// changed when the geometry moved.

#include "src/client/ui/vk_hud_internal.hpp"

#include "src/client/makers/vk_block_icon.hpp"

namespace vk1::detail {

void add_iso_icon(UiRenderer& ui, float x, float y, float size, const VoxelEngine::BlockType& type,
                  uint8_t alpha, float angle) {
    block_icon::add_block_icon(ui, x, y, size, type, alpha, angle);
}

}  // namespace vk1::detail
