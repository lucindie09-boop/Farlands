#ifndef FARLANDS_VK_BLOCK_GALLERY_HPP
#define FARLANDS_VK_BLOCK_GALLERY_HPP

// -----------------------------------------------------------------------------
// The block maker's gallery, on screen.
//
// The game's maker page (`src/godot_bindings/settings_menu_maker_blocks.cpp`) draws a grid of
// square cards along the top of the page, each holding one block as a lit cube, the picked card's
// border in the page's white, and the block's preview under them. V1 had the cards, the cube and
// the hit test (`vk_block_tools_gallery.cpp`) and nothing drew them: no screen called
// `draw_gallery`.
//
// This is that screen and no more: the pause column's Tools page opens it with its Block Maker
// row (`src/ui/tools_page.hpp`), a press picks a card, and Escape closes it. The page's own rows
// -- the painting tool, the colour, the noise, the grid, save and load -- are
// `ui/block_maker_page.hpp`'s and are not drawn here: V1 still has no painter behind them, and
// the gallery is one window of cards rather than the page's scrolling grid.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_block_tools.hpp"
#include "tools/vk/vk_ui.hpp"

#include "ui/widgets.hpp"

#include <cstdint>

namespace vk1 {
namespace detail {

// The cards one screen shows: the game's 96-unit card with 4 units between, as many to a row as
// the page's 400-unit box holds (`block_maker::gallery_columns`), and three rows under them. The
// page scrolls through the block registry; this screen draws the first window of it.
inline constexpr int32_t kGalleryColumns = 3;
inline constexpr int32_t kGalleryRows = 3;
inline constexpr int32_t kGalleryTiles = kGalleryColumns * kGalleryRows;

class BlockGallery {
public:
    void open();
    void close();
    [[nodiscard]] bool is_open() const { return open_; }
    // The card the player picked, as an index into the grid, or -1 before the first frame.
    [[nodiscard]] int32_t selected() const { return selected_; }
    // The block the picked card holds, or 0 for air before a grid is laid out.
    [[nodiscard]] int32_t block_id() const;
    // A press at a framebuffer point: the card under it is picked, and a point in a gap picks
    // nothing, which is the page's own far-edge rule.
    void press(float x, float y);
    // One frame: the cards this extent holds, then the panel, the cards and the picked block's
    // preview. `scale` is page units to pixels.
    void draw(UiRenderer& ui, VkExtent2D extent, float scale);

private:
    // The cards' rects for this extent, the panel they stand on, and the preview's own box.
    void layout(VkExtent2D extent, float scale);

    bool open_ = false;
    int32_t selected_ = 0;
    int32_t tile_count_ = 0;
    GalleryTile tiles_[kGalleryTiles] = {};
    farlands::ui::Rect panel_{};
    farlands::ui::Rect preview_{};
    float hint_y_ = 0.0f;
};

// The process's one gallery: the Tools page's row opens it and the HUD's overlay pass draws it.
BlockGallery& block_gallery();

// The HUD's own call: nothing while the gallery is closed.
void draw_block_gallery(UiRenderer& ui, VkExtent2D extent, float scale);

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_BLOCK_GALLERY_HPP
