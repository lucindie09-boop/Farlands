#ifndef FARLANDS_VK_BLOCK_TOOLS_HPP
#define FARLANDS_VK_BLOCK_TOOLS_HPP

// -----------------------------------------------------------------------------
// Brief 43's adapters: the wand's ghost, the maker's gallery, the icon sheet and the painter's
// grid. The rules are `render/wand_ghost.hpp`, `render/block_preview_math.hpp`,
// `render/block_icon_math.hpp`, `render/block_uv_overlay.hpp` and `ui/block_maker_page.hpp`;
// these files draw them and write the sheet.
//
// The gallery is drawn on screen, not in the world: a grid of the game's cards, each holding
// the block as the same lit cube a hotbar slot shows (`vk_block_icon.hpp`), with a hit test
// that answers the page's `kPickBlock` and the picked card's own border
// (`vk_block_tools_gallery.cpp`).
//
// What V1 does not have: the maker's painting. The preview's texels are the block's atlas layer,
// which V1 draws and does not edit, so the page's save and load have no painter behind them yet.
// -----------------------------------------------------------------------------

#include "render/wand_ghost.hpp"
#include "tools/vk/vk_ui.hpp"

#include <cstdint>

namespace VoxelEngine {
struct BlockType;
}

namespace vk1 {

class Overlay;

namespace detail {

// The ghost's wire box, through the overlay's own box primitive: the plan's corners, already
// moved one cell out by `wand_ghost::outline_max`.
void draw_wand_ghost(Overlay& overlay, const VoxelEngine::wand_ghost::Cell& min,
                     const VoxelEngine::wand_ghost::Cell& max);

// One card of the gallery, in screen pixels, and the block it holds.
struct GalleryTile {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    int32_t block_id = 0;
};

// The gallery's grid: `count` cards `card` pixels square with `gap` between them, `columns` to a
// row, the first card's top left at (x, y). Fills up to `max_tiles` and returns how many it laid
// out; the block is the registry's own order, as the game's gallery walks it.
int32_t gallery_tiles(float x, float y, float card, float gap, int32_t columns, int32_t count,
                      GalleryTile* out, int32_t max_tiles);

// The card under a pointer, or -1. A card's near edges are in and its far edges out, so two
// cards that touch cannot both answer one pixel.
int32_t gallery_hit(const GalleryTile* tiles, int32_t count, float px, float py);

// The page's cards: the game's frame, the picked card in the page's white, and each block as the
// slot icons' cube, turning at the gallery's own rate. `scale` is page units to pixels,
// `seconds` the run's clock.
void draw_gallery(UiRenderer& ui, const GalleryTile* tiles, int32_t count, int32_t selected,
                  float scale, float seconds);

// The preview: one block in the page's biggest card, `side` pixels square at (x, y), turned by
// the drag's yaw in degrees (`block_preview_math.hpp`'s orbit). `grid` draws the painter's texel
// grid over the cube's face square, which is the page's `maker_uv` switch.
void draw_preview(UiRenderer& ui, float x, float y, float side, const VoxelEngine::BlockType& type,
                  float yaw_degrees, bool grid = true);

// The painter's grid over one face, in screen pixels: one line a texel edge, at
// `block_uv_overlay.hpp`'s positions and its own width, in the shader's black at 0.9.
void draw_block_grid(UiRenderer& ui, float x, float y, float side, int32_t cells);

// `/testicons`: `count` icons on one sheet, written as a 24-bit BMP under `user://icons/`. The
// cube's faces take the block's fallback colour and the world's own face shades, because a
// headless run has no texture array to sample. False when the file cannot be written.
bool write_icon_sheet(const char* path, int32_t count);

// `--brief43-demo`: the rules' own numbers, printed with no window and no device.
int run_brief43_demo();

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_BLOCK_TOOLS_HPP
