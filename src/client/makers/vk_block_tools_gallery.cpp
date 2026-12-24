// The block maker's gallery and preview, drawn as the game draws them: a grid of square cards,
// each a framed tile holding the block as a lit cube, with the card's own spin, and the preview
// cube inside the same frame at the page's size.
//
// The game's numbers are `settings_menu_maker_blocks.cpp`: the card is 96 units, its border 2
// units and its corner 4 ( `:66`, `:75`), the gap between cards 4, and the three dark-scheme
// colours are `:205`. The pages' body width says how many cards fit (`block_preview_math.hpp`'s
// `gallery_columns`), and the cube is `vk_block_icon.hpp`, the same projection a hotbar slot
// uses. No painter exists on V1's side yet, so an icon shows the block's own atlas layer.

#include "src/client/makers/vk_block_tools.hpp"

#include "core/block_types.hpp"
#include "render/block_icon_math.hpp"
#include "render/block_uv_overlay.hpp"
#include "src/client/makers/vk_block_icon.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace vk1::detail {

namespace {

namespace icon = VoxelEngine::block_icon;

// The game's card, in page units (`settings_menu_maker_blocks.cpp:66`).
constexpr float kCardUnits = 96.0f;
constexpr float kBorderUnits = 2.0f;
constexpr float kCornerUnits = 4.0f;
// The cube's own margin inside the border: a card is 96 units and the game's cube does not touch
// its frame, so the icon keeps 8 units of air a side.
constexpr float kIconInsetUnits = 8.0f;

// The game's dark scheme: the card's fill, its border, and the border of the card that is picked
// (`:205`; the picked card takes the page's foreground, which is white).
constexpr UiColour kCardFill{36, 36, 43, 255};      // 0.14, 0.14, 0.17
constexpr UiColour kCardBorder{89, 89, 102, 255};   // 0.35, 0.35, 0.40
constexpr UiColour kPickedBorder{255, 255, 255, 255};
constexpr UiColour kPreviewBackdrop{20, 20, 24, 255};

// A rectangle with the corner the game gives a card, out of straight quads: the middle band, then
// one strip a row down each cap with the inset a circle of that radius has there. At a card's
// size four strips a cap reads as the rounded box the game's stylebox draws.
void add_rounded_rect(UiRenderer& ui, float x, float y, float w, float h, float radius,
                      UiColour colour) {
    if (w <= 0.0f || h <= 0.0f) return;
    const float r = std::min(radius, std::min(w, h) * 0.5f);
    if (r < 1.0f) {
        ui.add_rect(x, y, w, h, colour);
        return;
    }
    ui.add_rect(x, y + r, w, h - 2.0f * r, colour);
    const int32_t rows = std::max(1, static_cast<int32_t>(std::ceil(r)));
    const float row_h = r / static_cast<float>(rows);
    for (int32_t i = 0; i < rows; ++i) {
        const float dy = r - (static_cast<float>(i) + 0.5f) * row_h;
        const float half = std::sqrt(std::max(0.0f, r * r - dy * dy));
        const float inset = r - half;
        const float strip_w = w - 2.0f * inset;
        if (strip_w <= 0.0f) continue;
        ui.add_rect(x + inset, y + static_cast<float>(i) * row_h, strip_w, row_h, colour);
        ui.add_rect(x + inset, y + h - static_cast<float>(i + 1) * row_h, strip_w, row_h, colour);
    }
}

// The frame of one card: the border, then the fill inside it.
void add_card_frame(UiRenderer& ui, const GalleryTile& tile, float scale, UiColour border) {
    const float edge = kBorderUnits * scale;
    const float corner = kCornerUnits * scale;
    add_rounded_rect(ui, tile.x, tile.y, tile.w, tile.h, corner, border);
    add_rounded_rect(ui, tile.x + edge, tile.y + edge, tile.w - 2.0f * edge,
                     tile.h - 2.0f * edge, std::max(0.0f, corner - edge), kCardFill);
}

}  // namespace

int32_t gallery_tiles(float x, float y, float card, float gap, int32_t columns, int32_t count,
                      GalleryTile* out, int32_t max_tiles) {
    if (out == nullptr || max_tiles <= 0 || count <= 0 || card <= 0.0f) return 0;
    if (columns <= 0) columns = 1;
    const float stride = card + gap;
    const int32_t drawn = std::min(count, max_tiles);
    for (int32_t i = 0; i < drawn; ++i) {
        // The rule's own grid: the cell is a tile and a gap, and the caller's origin is its
        // first corner (`block_preview_math.hpp`'s `gallery_cell`).
        const int32_t column = i % columns;
        const int32_t row = i / columns;
        out[i].x = x + static_cast<float>(column) * stride;
        out[i].y = y + static_cast<float>(row) * stride;
        out[i].w = card;
        out[i].h = card;
        out[i].block_id = i + 1;  // the registry's order is the gallery's order
    }
    return drawn;
}

int32_t gallery_hit(const GalleryTile* tiles, int32_t count, float px, float py) {
    if (tiles == nullptr || count <= 0) return -1;
    for (int32_t i = 0; i < count; ++i) {
        // A card's near edges are in and its far edges out, as the page's own hit tests read.
        if (px >= tiles[i].x && px < tiles[i].x + tiles[i].w && py >= tiles[i].y &&
            py < tiles[i].y + tiles[i].h) {
            return i;
        }
    }
    return -1;
}

void draw_gallery(UiRenderer& ui, const GalleryTile* tiles, int32_t count, int32_t selected,
                  float scale, float seconds) {
    if (tiles == nullptr || count <= 0 || scale <= 0.0f) return;
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    const float edge = kBorderUnits * scale;
    const float air = kIconInsetUnits * scale;
    for (int32_t i = 0; i < count; ++i) {
        const GalleryTile& tile = tiles[i];
        add_card_frame(ui, tile, scale, i == selected ? kPickedBorder : kCardBorder);
        const float side = std::min(tile.w, tile.h) - 2.0f * (edge + air);
        if (side <= 0.0f) continue;
        const VoxelEngine::BlockType& type =
            registry.get_block(static_cast<VoxelEngine::BlockID>(tile.block_id));
        // The game's cards spin; a card's own phase keeps a row from being one pose repeated.
        const double turn = icon::turn_degrees(static_cast<double>(seconds) + 0.5 * i, 4.0);
        const float angle = static_cast<float>(turn * 3.14159265358979 / 180.0);
        block_icon::add_block_icon(ui, tile.x + (tile.w - side) * 0.5f,
                                   tile.y + (tile.h - side) * 0.5f, side, type, 255, angle);
    }
}

void draw_preview(UiRenderer& ui, float x, float y, float side, const VoxelEngine::BlockType& type,
                  float yaw_degrees, bool grid) {
    if (side <= 0.0f) return;
    // The preview is the page's biggest card: the same frame, a darker fill behind the cube, and
    // the drag's own yaw (`block_preview_math.hpp`'s orbit) turning it.
    const GalleryTile frame{x, y, side, side, 0};
    const float scale = side / kCardUnits;
    add_card_frame(ui, frame, scale, kCardBorder);
    const float edge = kBorderUnits * scale;
    add_rounded_rect(ui, x + edge, y + edge, side - 2.0f * edge, side - 2.0f * edge,
                     std::max(0.0f, (kCornerUnits - kBorderUnits) * scale), kPreviewBackdrop);
    const float air = kIconInsetUnits * scale;
    const float cube = side - 2.0f * (edge + air);
    if (cube <= 0.0f) return;
    const float angle = static_cast<float>(yaw_degrees * 3.14159265358979 / 180.0);
    block_icon::add_block_icon(ui, x + (side - cube) * 0.5f, y + (side - cube) * 0.5f, cube, type,
                               255, angle);
    // The painter's grid over the cube: the page's `maker_uv` switch. It is drawn on the cube's
    // own square, so a corner outside the silhouette carries it too -- the game's shader measures
    // per fragment and covers only the faces.
    if (grid) draw_block_grid(ui, x + (side - cube) * 0.5f, y + (side - cube) * 0.5f, cube,
                             VoxelEngine::block_uv::kCells);
}

}  // namespace vk1::detail
