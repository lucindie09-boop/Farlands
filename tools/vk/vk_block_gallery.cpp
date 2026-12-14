// The block maker's gallery on screen: the game's cards, the picked card's white border, the
// block's own preview under them, and the press that picks one.
//
// The numbers are the game's (`src/godot_bindings/settings_menu_maker_blocks.cpp`): a 96-unit
// card, 4 units between, the border 2 and the corner 4, and the page's 400-unit box. The card is
// drawn by `draw_gallery` (`vk_block_tools_gallery.cpp`), so the picture the player presses is the
// picture the hit test walks.

#include "tools/vk/vk_block_gallery.hpp"

#include "core/block_types.hpp"
#include "core/platform.hpp"
#include "tools/vk/vk_hud_internal.hpp"
#include "ui/block_maker_page.hpp"
#include "tools/vk/vk_menu_widgets.hpp"
#include "tools/vk/vk_widgets.hpp"

#include <algorithm>
#include <cmath>

namespace vk1 {
namespace detail {

namespace {

namespace maker = farlands::ui::block_maker;

// The game's card and gap, the page's margin, and the page's own 400-unit box.
constexpr float kCardUnits = 96.0f;
constexpr float kGapUnits = 4.0f;
constexpr float kPadUnits = 8.0f;
constexpr float kPanelWUnits = 400.0f;
// The line under the preview: what the screen is, and the key that leaves it.
constexpr float kHintUnits = 12.0f;
// The preview's own yaw: the page opens its cube at an angle a person can read, and V1 has no
// drag to turn it yet.
constexpr float kPreviewYaw = 30.0f;

constexpr UiColour kPanelFrame{255, 255, 255, 220};
constexpr UiColour kPanelFill{28, 28, 32, 232};
// The hint's grey: the settings pages' own, readable on the plate without shouting.
constexpr UiColour kHintText{190, 190, 190, 255};

}  // namespace

BlockGallery& block_gallery() {
    static BlockGallery gallery;
    return gallery;
}

void BlockGallery::open() {
    open_ = true;
    selected_ = 0;
    tile_count_ = 0;
}

void BlockGallery::close() {
    open_ = false;
    tile_count_ = 0;
}

int32_t BlockGallery::block_id() const {
    if (selected_ < 0 || selected_ >= tile_count_) return 0;
    return tiles_[selected_].block_id;
}

void BlockGallery::press(float x, float y) {
    if (!open_) return;
    // A card the last frame drew answers the press: the picture on screen is the one hit, which
    // is why the grid is kept between frames.
    const int32_t hit = gallery_hit(tiles_, tile_count_, x, y);
    if (hit >= 0) selected_ = hit;
}

void BlockGallery::layout(VkExtent2D extent, float scale) {
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    // Block 0 is air: the gallery holds the blocks a person can place, in the registry's own
    // order, which is the order the game's cards walk.
    const int32_t blocks = static_cast<int32_t>(registry.get_count()) - 1;
    const int32_t count = std::clamp(blocks, 0, kGalleryTiles);
    // The columns the page's own rule gives this box: as many 96-unit cards as its width holds.
    const int32_t columns = maker::gallery_columns(
        static_cast<int32_t>(kPanelWUnits - 2.0f * kPadUnits), static_cast<int32_t>(kCardUnits),
        static_cast<int32_t>(kGapUnits));
    const int32_t rows = count > 0 ? (count + columns - 1) / columns : 1;

    const float grid_h = static_cast<float>(rows) * (kCardUnits + kGapUnits) - kGapUnits;
    const float panel_h = kPadUnits + grid_h + kGapUnits + kCardUnits + kHintUnits + kPadUnits;
    panel_.x = (static_cast<float>(extent.width) - kPanelWUnits * scale) * 0.5f;
    panel_.y = (static_cast<float>(extent.height) - panel_h * scale) * 0.5f;
    panel_.w = kPanelWUnits * scale;
    panel_.h = panel_h * scale;

    const float x = panel_.x + kPadUnits * scale;
    const float y = panel_.y + kPadUnits * scale;
    tile_count_ = gallery_tiles(x, y, kCardUnits * scale, kGapUnits * scale, columns, count, tiles_,
                                kGalleryTiles);
    // The preview stands centred under the grid, at the page's biggest card.
    const float side = kCardUnits * scale;
    preview_.x = panel_.x + (panel_.w - side) * 0.5f;
    preview_.y = y + grid_h * scale + kGapUnits * scale;
    preview_.w = side;
    preview_.h = side;
    hint_y_ = preview_.y + side + kGapUnits * scale;
}

void BlockGallery::draw(UiRenderer& ui, VkExtent2D extent, float scale) {
    if (!open_ || scale <= 0.0f || extent.width == 0 || extent.height == 0) return;
    layout(extent, scale);

    // The world behind it dimmed, as every screen over the world is, then the page's own plate.
    ui.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                static_cast<float>(extent.height), hud_detail::kDimColour);
    draw_slice_panel(ui, panel_, scale, kPanelFrame, kPanelFill);

    // The cards: the game's frame, the picked one in the page's white, each block as the slot
    // icons' cube turning on the run's clock.
    const double seconds = farlands::active_platform().monotonic_seconds();
    draw_gallery(ui, tiles_, tile_count_, selected_, scale, static_cast<float>(seconds));

    // The picked block's preview, and the painter's texel grid over it, which the page's own
    // `maker_uv` switch opens with.
    const int32_t id = block_id();
    if (id > 0) {
        const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
        const VoxelEngine::BlockType& type =
            registry.get_block(static_cast<VoxelEngine::BlockID>(id));
        draw_preview(ui, preview_.x, preview_.y, preview_.w, type, kPreviewYaw, true);
    }

    // The hint line: the screen's name and the key that leaves it, as the game's pages hint.
    const float text_scale = scale * hud_detail::font_scale(hud_detail::kMenuFontUnits);
    draw_line(ui, panel_.x + kPadUnits * scale, hint_y_, "Block Maker   -   Escape closes",
              kHintText, text_scale);
}

void draw_block_gallery(UiRenderer& ui, VkExtent2D extent, float scale) {
    block_gallery().draw(ui, extent, scale);
}

}  // namespace detail
}  // namespace vk1
