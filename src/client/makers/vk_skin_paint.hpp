#ifndef FARLANDS_VK_SKIN_PAINT_HPP
#define FARLANDS_VK_SKIN_PAINT_HPP

// -----------------------------------------------------------------------------
// The skin maker's paint pass, V1's side: the skin a run wears, the tool, the colour and the
// undo stack, plus the canvas the maker's page draws it on.
//
// The rule is `render/skin_paint.hpp` (the cells a tool touches, and what an undo restores);
// this pair holds the image and turns a pointer into texels. What the game's `SkinPreview` does
// with a ray through the body's triangles, V1 does with the canvas rectangle the page draws: one
// face of the atlas, whole texels, so a press is a texel rather than a ray hit.
//
// The pixel buffer is the run's skin image, the same `farlands::skin::Image` `load_body_skin`
// decodes and the body's palette is taken from, so an edit reaches the next frame's body once the
// palette is read again (`skin_palette`).
// -----------------------------------------------------------------------------

#include "core/skin_manager.hpp"
#include "core/skin_pixels.hpp"
#include "render/skin_paint.hpp"

#include <array>
#include <cstdint>

namespace vk1 {

class Window;

namespace detail {

class UiRenderer;

struct SkinPainter {
    // The pixels the pass edits. A copy of the run's skin, so a bad stroke does not leave the
    // file's own image half painted.
    farlands::skin::Image image;
    // The face the canvas shows and the pass clips to, in the image's own texels.
    farlands::skin::Rect face{};
    VoxelEngine::skin_paint::Tool tool = VoxelEngine::skin_paint::Tool::kDraw;
    VoxelEngine::skin_paint::History history;
    std::array<std::uint8_t, 4> colour{255, 255, 255, 255};
    int32_t radius = 0;

    bool painting = false;
    bool boxing = false;
    // True while the newest stroke is the one this drag opened, so a drag appends to it and
    // never to a stroke an earlier tool left in the stack.
    bool stroke_open = false;
    int32_t last_x = -1;
    int32_t last_y = -1;
    // The body mode's bounds: `hit_face` is the atlas rectangle the press's ray landed on
    // (the game's fill floods that face and its box stays inside it), set by the page before
    // `skin_press` and consumed by it. `box_face` is the same rectangle remembered for the
    // drag and the release, so a box cannot leave the face it opened on. Both invalid means
    // the canvas path: `face` alone bounds everything, as before.
    farlands::skin::Rect hit_face{};
    farlands::skin::Rect box_face{};
    int32_t anchor_x = 0;
    int32_t anchor_y = 0;
    int32_t box_x = 0;
    int32_t box_y = 0;

    // What the last stroke did, for the page's line and for a run's proof.
    int32_t strokes = 0;
    int32_t last_texels = 0;
};

// A painter over `image`, its canvas on the head's front face, in `colour`.
[[nodiscard]] SkinPainter make_skin_painter(const farlands::skin::Image& image,
                                            std::array<std::uint8_t, 4> colour);

// The page's tool button: one press either way, in the game's order draw, fill, box.
void cycle_skin_tool(SkinPainter& painter);

// The pointer's three states, in the canvas's own texels. Each returns the texels it changed:
// the press starts a stroke, a drag extends it (draw and box), and the release ends it. A fill
// paints on the press. A release with no press does nothing.
int32_t skin_press(SkinPainter& painter, int32_t x, int32_t y);
int32_t skin_drag(SkinPainter& painter, int32_t x, int32_t y);
int32_t skin_release(SkinPainter& painter, int32_t x, int32_t y);

// The page's UNDO button: pops the newest stroke. False when there is nothing to undo.
bool skin_undo(SkinPainter& painter);

// The run's palette over the painted image, for the body's colours.
[[nodiscard]] farlands::skin::Palette skin_palette(const SkinPainter& painter);

// Where a pointer at (px, py) falls on the canvas drawn at (x, y) `side` pixels wide. False when
// it is off the canvas, or when the painter has no face.
[[nodiscard]] bool skin_texel_at(const SkinPainter& painter, float px, float py, float x, float y,
                                 float side, int32_t& out_x, int32_t& out_y);

// The canvas: the face's texels as solid quads, the box's own outline while one is dragged, and
// the texel grid when the page's switch is on.
void draw_skin_canvas(UiRenderer& ui, const SkinPainter& painter, float x, float y, float side,
                      bool grid);

// The mouse: a press on the canvas starts a stroke, the held button drags it, the release ends
// it. `window` answers the button, and the pointer is already in HUD pixels. True when this
// frame changed the skin, so a caller knows to redraw.
bool skin_pointer(SkinPainter& painter, const Window& window, float px, float py, float x, float y,
                  float side);

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_SKIN_PAINT_HPP
