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
#include "schematic/paste_plan.hpp"
#include "src/client/ui/vk_ui.hpp"

#include <cstdint>
#include <string>

namespace VoxelEngine {
struct BlockType;
}

namespace VoxelEngine {
class BlockEditor;
}

namespace vk1 {

class Overlay;

namespace detail {

// The ghost's wire box, through the overlay's own box primitive: the plan's corners, already
// moved one cell out by `wand_ghost::outline_max`.
void draw_wand_ghost(Overlay& overlay, const VoxelEngine::wand_ghost::Cell& min,
                     const VoxelEngine::wand_ghost::Cell& max);

// The wand's tool: the game's two anchors, its ghost and its confirm, over the paste path.
//
// The game's wand (`wand.cpp`) anchors a ghost on the cell a block would be placed in, moves it
// on the next right click, and writes the build on a left click; `wand_ghost::answer_for` is the
// same table of clicks. The plan behind the ghost is the paste path's (`paste_at_cell`), which is
// the plan `/paste` writes, so a build the wand places is a build the paste path places -- the
// ghost and the write cannot disagree, and the undo the editor keeps is the same one.
//
// The build file is picked outside this file (in the game it is the wand's own menu). Until one
// is set the tool has no ghost, and a click says so rather than writing nothing silently. There
// is one wand in a process, so `wand_tool()` is the one the item's press reaches.
class WandTool {
public:
    // The build file the wand would place. Empty is a wand with nothing picked yet.
    void set_file(const std::string& path) { path_ = path; }
    [[nodiscard]] bool picked() const { return !path_.empty(); }
    [[nodiscard]] bool has_ghost() const { return has_ghost_; }
    // The plan's own volume, for a hint line: `0` while there is no ghost.
    [[nodiscard]] int32_t cells() const;

    // A right click: plan the file with its content anchored on `x, y, z` -- the cell a block
    // would be placed in -- without writing (`wand_ghost::anchor_from_hit` says the same thing).
    // A move is the same call, which is why the game's two are one here. False with a reason.
    bool anchor(VoxelEngine::BlockEditor& editor, int32_t x, int32_t y, int32_t z,
                std::string* error = nullptr);
    // A left click with a ghost: the plan planned again at the anchor it was planned at, and this
    // time written through the game's editor. The ghost goes: the build is in the world.
    bool place(VoxelEngine::BlockEditor& editor, std::string* error = nullptr);
    // Escape, or a ghost whose file went away: the ghost alone goes, the world is untouched.
    void cancel();
    // The ghost, every frame from the anchor to the place or the cancel: nothing while there is
    // none. The cells the plan touches are the counters' own, so the box is the volume.
    void draw(Overlay& overlay) const;

private:
    std::string path_;
    VoxelEngine::schematic::PasteOptions options_{};
    bool has_ghost_ = false;
    // The cell the right click named: the plan is made again there, so the write is the plan.
    VoxelEngine::wand_ghost::Cell anchor_{};
    // The plan's own box, which is what the ghost draws.
    VoxelEngine::wand_ghost::Cell min_{};
    VoxelEngine::wand_ghost::Cell max_{};
};

// The process's one wand tool: the item's press reaches it (`vk_edit.cpp`), and the frame loop
// draws its ghost.
WandTool& wand_tool();

// The ghost, for a caller that has the overlay and not the tool: nothing while there is none.
void draw_wand_tool(Overlay& overlay);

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
