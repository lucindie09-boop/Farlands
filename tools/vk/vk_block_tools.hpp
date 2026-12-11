#ifndef FARLANDS_VK_BLOCK_TOOLS_HPP
#define FARLANDS_VK_BLOCK_TOOLS_HPP

// -----------------------------------------------------------------------------
// Brief 43's adapters: the wand's ghost, the maker's gallery, the icon sheet and the painter's
// grid. The rules are `render/wand_ghost.hpp`, `render/block_preview_math.hpp`,
// `render/block_icon_math.hpp`, `render/block_uv_overlay.hpp` and `ui/block_maker_page.hpp`;
// this pair only draws them and writes the sheet.
//
// What V1 does not have: the maker's painting. The preview's texels are the block's atlas layer,
// which V1 draws and does not edit, so the page's save and load have no painter behind them yet.
// -----------------------------------------------------------------------------

#include "render/wand_ghost.hpp"

#include <cstdint>

namespace vk1 {

class Overlay;

namespace detail {

// The ghost's wire box, through the overlay's own box primitive: the plan's corners, already
// moved one cell out by `wand_ghost::outline_max`.
void draw_wand_ghost(Overlay& overlay, const VoxelEngine::wand_ghost::Cell& min,
                     const VoxelEngine::wand_ghost::Cell& max);

// The maker's gallery: one wire cube a block, laid out by `columns` from (x, y, z), a block a
// tile with a block between them.
void draw_gallery(Overlay& overlay, int32_t count, int32_t columns, float x, float y, float z);

// `/testicons`: `count` icons on one sheet, written as a 24-bit BMP under `user://icons/`. The
// cube's faces take the block's fallback colour and the world's own face shades, because a
// headless run has no texture array to sample. False when the file cannot be written.
bool write_icon_sheet(const char* path, int32_t count);

// `--brief43-demo`: the rules' own numbers, printed with no window and no device.
int run_brief43_demo();

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_BLOCK_TOOLS_HPP
