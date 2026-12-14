#ifndef FARLANDS_VK_BLOCK_GALLERY_HPP
#define FARLANDS_VK_BLOCK_GALLERY_HPP

// -----------------------------------------------------------------------------
// The block maker, on screen: the game's cards, the picked block's painted cube, the face's
// canvas, and the page's rows.
//
// The game's maker page (`src/godot_bindings/settings_menu_maker_blocks.cpp`) draws a grid of
// square cards along the top, each holding one block as a lit cube, the picked card's border in
// the page's white, and under them the preview cube and the page's own rows: the painting tool,
// the colour, the noise, the texel grid, undo, save and load. The card grid and its hit test are
// V1's (`vk_block_tools_gallery.cpp`); this screen puts them with the painter.
//
// The painter is `vk_block_painter.*`: the picked block's front face as a 16x16 image, painted
// with the skin painter's own rules. The cube above the canvas re-skins from that image, so a
// stroke is visible on the block and not only on the flat face. Save writes a texture pack under
// `user://packs/v1paint/` and load reads it back, which is what the page's two rows were missing.
//
// The screen is opened by the pause column's Tools page (`src/ui/tools_page.hpp`) and Escape
// closes it. It shows one window of the registry rather than the page's scrolling grid.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_block_painter.hpp"
#include "tools/vk/vk_block_tools.hpp"
#include "tools/vk/vk_ui.hpp"

#include "ui/widgets.hpp"

#include <cstdint>

namespace vk1 {

class Window;

namespace detail {

// The cards one screen shows: the game's card with 4 units between, as many to a row as the
// page's 400-unit box holds (`block_maker::gallery_columns`), and two rows under them.
inline constexpr int32_t kGalleryColumns = 3;
inline constexpr int32_t kGalleryRows = 2;
inline constexpr int32_t kGalleryTiles = kGalleryColumns * kGalleryRows;
// The page's eight swatches, in `farlands::ui::skin_maker::swatches()`'s order.
inline constexpr int32_t kGallerySwatches = 8;

class BlockGallery {
public:
    void open();
    void close();
    [[nodiscard]] bool is_open() const { return open_; }
    // The card the player picked, as an index into the grid, or -1 before the first frame.
    [[nodiscard]] int32_t selected() const { return selected_; }
    // The block the picked card holds, or 0 for air before a grid is laid out.
    [[nodiscard]] int32_t block_id() const;
    // The pointer, once a frame while the screen is open, in framebuffer pixels. A press on a
    // card picks it, a press on the canvas paints (a drag extends the stroke), and a press on a
    // row does its answer. The button's edges are tracked here, so a caller only hands in the
    // position.
    void pointer(Window& window, float px, float py);
    // One frame: the panel, the cards, the painted cube, the canvas and the rows.
    void draw(UiRenderer& ui, VkExtent2D extent, float scale);
    // The painter, for a run that wants to check the image it seeded.
    [[nodiscard]] const BlockPainter& painter() const { return painter_; }
    // The page's noise row, which is a stored one (`gui/block_noise`): the file sets it and the
    // slider's drag marks it for the save.
    [[nodiscard]] float noise() const { return painter_.noise; }
    void set_noise(float value) { painter_.noise = value; }

private:
    // The cards' rects for this extent, the panel they stand on, the canvas, and the rows.
    void layout(VkExtent2D extent, float scale);
    // A press at a point: the cards first, then the canvas, then the rows.
    void press(float px, float py);
    // The six rows and their answers, one branch each.
    void press_row(float px, float py);

    bool open_ = false;
    int32_t selected_ = 0;
    int32_t tile_count_ = 0;
    GalleryTile tiles_[kGalleryTiles] = {};
    farlands::ui::Rect panel_{};
    farlands::ui::Rect preview_{};
    farlands::ui::Rect canvas_{};
    farlands::ui::Rect swatch_[kGallerySwatches] = {};
    farlands::ui::Rect tool_row_{};
    farlands::ui::Rect noise_row_{};
    farlands::ui::Rect undo_row_{};
    farlands::ui::Rect grid_row_{};
    farlands::ui::Rect save_row_{};
    farlands::ui::Rect load_row_{};
    float hint_y_ = 0.0f;
    // The painter the canvas and the cube show, and the button's state between frames.
    BlockPainter painter_{};
    bool left_down_ = false;
    // The block the painter's image belongs to, so a new card is seen even before a frame draws.
    int32_t painted_block_ = -1;
};

// The process's one gallery: the Tools page's row opens it and the HUD's overlay pass draws it.
BlockGallery& block_gallery();

// The HUD's own call: nothing while the gallery is closed.
void draw_block_gallery(UiRenderer& ui, VkExtent2D extent, float scale);

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_BLOCK_GALLERY_HPP
