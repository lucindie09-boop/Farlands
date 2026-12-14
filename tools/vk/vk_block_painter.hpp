#ifndef FARLANDS_VK_BLOCK_PAINTER_HPP
#define FARLANDS_VK_BLOCK_PAINTER_HPP

// -----------------------------------------------------------------------------
// The block painter's texels, V1's side: one face of a block as an RGBA image, the page's three
// tools, the undo stack, and the two files a save writes.
//
// The rule is `render/skin_paint.hpp`, shared with the skin painter: draw bridges its samples at
// half a texel, fill paints the whole face, box paints between the press and the release, and an
// undo is one press-to-release. The canvas here is the whole image rather than an atlas island,
// because a block face is one 16x16 picture and every face of the cube shows it.
//
// The image starts as the block's own `assets/textures/blocks/<name>.png`, decoded by the same
// reader the texture array uses; a block without a file gets a flat colour seeded from its name,
// so the canvas is never empty. A save is a texture pack (`user://packs/v1paint/`): a pack.json
// plus `assets/textures/<name>.png`, which the game's pack reader already knows how to load.
// -----------------------------------------------------------------------------

#include "core/skin_pixels.hpp"
#include "render/skin_paint.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace vk1 {
namespace detail {

class UiRenderer;

// The pack a save writes. The name is the folder the pack reader lists, and the label is what
// pack.json calls itself.
inline constexpr const char* kBlockPackDir = "user://packs/v1paint";
inline constexpr const char* kBlockPackFolder = "v1paint";
inline constexpr const char* kBlockPackLabel = "V1 Painter";
// A block texture is 16x16 in the game's own art; a larger file keeps its own size.
inline constexpr int32_t kBlockTexels = 16;

struct BlockPainter {
    // The pixels the pass edits: one block face, whole texels.
    farlands::skin::Image image;
    VoxelEngine::skin_paint::Tool tool = VoxelEngine::skin_paint::Tool::kDraw;
    VoxelEngine::skin_paint::History history;
    std::array<std::uint8_t, 4> colour{255, 255, 255, 255};
    int32_t radius = 0;
    // The block the image belongs to, and the texture name its file is saved under.
    int32_t block_id = 0;
    std::string texture_name;
    // The page's noise row, on its 0..100 scale. It is drawn and stored; it does not touch the
    // pixels, because V1's maker has no noise generator behind the value.
    float noise = 0.0f;
    bool grid = true;

    // The stroke in progress: the same flags `SkinPainter` keeps, for the same reasons.
    bool painting = false;
    bool boxing = false;
    bool stroke_open = false;
    int32_t last_x = -1;
    int32_t last_y = -1;
    int32_t anchor_x = 0;
    int32_t anchor_y = 0;
    int32_t box_x = 0;
    int32_t box_y = 0;
    // What the last stroke did, for the screen's own line.
    int32_t strokes = 0;
    int32_t last_texels = 0;
};

// A painter seeded from a block: its front face's image, its texture name, and a flat colour
// when the file will not decode. `block_id` 0 answers an empty painter.
[[nodiscard]] BlockPainter make_block_painter(int32_t block_id);

// The same on an existing painter: a new block re-seeds the image and clears the undo stack,
// because a stroke from one block's face must never be undone onto another's.
void block_painter_seed(BlockPainter& painter, int32_t block_id);

// The page's tool button: draw -> fill -> box. A tool change mid-stroke ends the stroke, so a
// half-drawn box cannot be left with no undo step over it.
void block_painter_cycle_tool(BlockPainter& painter);

// The pointer's three states, in the image's own texels. Each returns the texels it changed.
int32_t block_painter_press(BlockPainter& painter, int32_t x, int32_t y);
int32_t block_painter_drag(BlockPainter& painter, int32_t x, int32_t y);
int32_t block_painter_release(BlockPainter& painter, int32_t x, int32_t y);

// The page's UNDO button. False when there is nothing to undo.
bool block_painter_undo(BlockPainter& painter);

// A press at (px, py) on the canvas drawn at (x, y) `side` pixels wide, as a texel. False when
// the point is off the canvas.
[[nodiscard]] bool block_painter_texel_at(const BlockPainter& painter, float px, float py,
                                          float x, float y, float side, int32_t& out_x,
                                          int32_t& out_y);

// The canvas: the face's texels as solid quads, the box's outline while one is dragged, and the
// painter's texel grid when the page's switch is on.
void draw_block_canvas(UiRenderer& ui, const BlockPainter& painter, float x, float y, float side,
                       bool grid);

// A save: pack.json and the face's PNG under `user://packs/v1paint/`. False with the reason.
[[nodiscard]] bool block_painter_save(const BlockPainter& painter, std::string* error = nullptr);

// A load: the same PNG read back into the painter. False with the reason.
[[nodiscard]] bool block_painter_load(BlockPainter& painter, std::string* error = nullptr);

// `--block-painter-demo`: seed, draw, box, fill, undo, save and load, printed with no window and
// no GPU. Returns the process exit code.
int run_block_painter_demo();

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_BLOCK_PAINTER_HPP
