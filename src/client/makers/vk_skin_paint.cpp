// The paint pass's own half: the image, the tool, the undo stack, and the pointer.

#include "src/client/makers/vk_skin_paint.hpp"

#include "src/client/makers/vk_skin_tools.hpp"
#include "src/client/ui/vk_ui.hpp"
#include "src/client/platform/vk_window.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace vk1 {
namespace detail {

namespace paint = VoxelEngine::skin_paint;

namespace {

// The face's texels as the image's own: an HD skin scales the 64-wide rectangle, so the canvas
// and the pass agree on which rectangle is being painted.
farlands::skin::Rect face_of(const farlands::skin::Image& image) {
    if (image.width <= 0) return farlands::skin::kHeadFront;
    return farlands::skin::scaled(farlands::skin::kHeadFront, image.width);
}

// A texel clamped to the face: a release outside the canvas ends the box at its edge, which is
// what the game's `clamp` does with a cursor past the mesh.
bool clamp_to_face(const farlands::skin::Rect& face, int32_t& x, int32_t& y) {
    if (!face.valid()) return false;
    x = std::clamp(x, face.x, face.x + face.w - 1);
    y = std::clamp(y, face.y, face.y + face.h - 1);
    return true;
}

}  // namespace

SkinPainter make_skin_painter(const farlands::skin::Image& image,
                              std::array<std::uint8_t, 4> colour) {
    SkinPainter painter;
    painter.image = image;
    painter.face = face_of(painter.image);
    painter.colour = colour;
    return painter;
}

void cycle_skin_tool(SkinPainter& painter) {
    painter.tool = paint::next_tool(painter.tool);
    // A tool change mid-stroke would leave half a box painted and no stroke to undo it.
    painter.painting = false;
    painter.boxing = false;
    painter.stroke_open = false;
    painter.box_face = farlands::skin::Rect{};
}

int32_t skin_press(SkinPainter& painter, int32_t x, int32_t y) {
    if (painter.image.empty() || !clamp_to_face(painter.face, x, y)) return 0;
    // The face this press landed on: the body's ray hit names it, the canvas's own rect is
    // the fallback, exactly the canvas's old bound.
    const farlands::skin::Rect press_face =
        painter.hit_face.valid() ? painter.hit_face : painter.face;
    painter.hit_face = farlands::skin::Rect{};
    painter.painting = true;
    painter.last_x = x;
    painter.last_y = y;
    painter.anchor_x = x;
    painter.anchor_y = y;
    painter.box_x = x;
    painter.box_y = y;
    painter.stroke_open = false;
    painter.box_face = press_face;

    std::vector<int32_t> cells;
    paint::Stroke stroke;
    int32_t changed = 0;
    switch (painter.tool) {
        case paint::Tool::kDraw:
            paint::brush_cells(x, y, painter.radius, painter.image.width, painter.image.height,
                               cells);
            changed = paint::apply(painter.image, cells, painter.colour, stroke);
            painter.stroke_open = painter.history.push(std::move(stroke));
            if (painter.stroke_open) ++painter.strokes;
            break;
        case paint::Tool::kFill:
            // The face that was pressed floods, which on the body is the ray's own hit
            // rectangle and on the canvas the head's front, as the game's fill_face does.
            paint::face_cells(press_face, painter.image.width, painter.image.height, cells);
            changed = paint::apply(painter.image, cells, painter.colour, stroke);
            if (painter.history.push(std::move(stroke))) ++painter.strokes;
            painter.painting = false;
            break;
        case paint::Tool::kBox:
            // The box paints on the release, as one stroke, so one undo step is what is on
            // screen. The game paints it live and trims it from a snapshot on release; the
            // rectangle after the release and the step it leaves are the same.
            painter.boxing = true;
            break;
    }
    painter.last_texels = changed;
    return changed;
}

int32_t skin_drag(SkinPainter& painter, int32_t x, int32_t y) {
    if (!painter.painting || painter.image.empty()) return 0;
    // A box stays on the face it opened on; a draw is free over the whole canvas bound.
    const farlands::skin::Rect bound =
        painter.tool == paint::Tool::kBox && painter.box_face.valid() ? painter.box_face
                                                                       : painter.face;
    if (!clamp_to_face(bound, x, y)) return 0;
    if (painter.tool == paint::Tool::kBox) {
        painter.box_x = x;
        painter.box_y = y;
        return 0;
    }
    if (painter.tool != paint::Tool::kDraw) return 0;
    if (x == painter.last_x && y == painter.last_y) return 0;

    std::vector<int32_t> cells;
    // The seam rule: a jump past two texels is a new island, so the sample is painted alone
    // rather than bridged across the atlas.
    paint::line_cells(painter.last_x, painter.last_y, x, y, painter.radius, painter.image.width,
                      painter.image.height, cells);
    paint::Stroke stroke;
    const int32_t changed = paint::apply(painter.image, cells, painter.colour, stroke);
    painter.last_x = x;
    painter.last_y = y;
    // A drag is one stroke from press to release: the samples append to the open stroke rather
    // than starting one a sample, or a single drag would need a dozen undos.
    if (!stroke.empty()) {
        if (painter.stroke_open && !painter.history.strokes.empty()) {
            paint::Stroke& open = painter.history.strokes.back();
            open.insert(open.end(), stroke.begin(), stroke.end());
        } else {
            painter.stroke_open = painter.history.push(std::move(stroke));
            if (painter.stroke_open) ++painter.strokes;
        }
    }
    painter.last_texels = changed;
    return changed;
}

int32_t skin_release(SkinPainter& painter, int32_t x, int32_t y) {
    if (!painter.painting) return 0;
    painter.painting = false;
    painter.stroke_open = false;
    if (!painter.boxing) {
        painter.last_x = -1;
        painter.last_y = -1;
        return 0;
    }
    painter.boxing = false;
    const farlands::skin::Rect bound = painter.box_face.valid() ? painter.box_face
                                                              : painter.face;
    painter.box_face = farlands::skin::Rect{};
    if (!clamp_to_face(bound, x, y)) return 0;
    painter.box_x = x;
    painter.box_y = y;
    std::vector<int32_t> cells;
    paint::box_cells(painter.anchor_x, painter.anchor_y, x, y, painter.image.width,
                     painter.image.height, cells);
    paint::Stroke stroke;
    const int32_t changed = paint::apply(painter.image, cells, painter.colour, stroke);
    if (painter.history.push(std::move(stroke))) ++painter.strokes;
    painter.last_texels = changed;
    return changed;
}

bool skin_undo(SkinPainter& painter) {
    painter.painting = false;
    painter.boxing = false;
    painter.stroke_open = false;
    painter.box_face = farlands::skin::Rect{};
    if (!paint::undo(painter.image, painter.history)) return false;
    painter.last_texels = 0;
    return true;
}

farlands::skin::Palette skin_palette(const SkinPainter& painter) {
    return farlands::skin::palette_of(painter.image);
}

bool skin_texel_at(const SkinPainter& painter, float px, float py, float x, float y, float side,
                   int32_t& out_x, int32_t& out_y) {
    if (!painter.face.valid() || side <= 0.0f) return false;
    if (px < x || py < y || px >= x + side || py >= y + side) return false;
    const float step = side / static_cast<float>(painter.face.w);
    const float down = side / static_cast<float>(painter.face.h);
    const auto column = static_cast<int32_t>((px - x) / step);
    const auto row = static_cast<int32_t>((py - y) / down);
    out_x = painter.face.x + std::min(column, painter.face.w - 1);
    out_y = painter.face.y + std::min(row, painter.face.h - 1);
    return true;
}

void draw_skin_canvas(UiRenderer& ui, const SkinPainter& painter, float x, float y, float side,
                      bool grid) {
    if (!painter.face.valid() || side <= 0.0f || painter.image.empty()) return;
    const float step = side / static_cast<float>(painter.face.w);
    const float down = side / static_cast<float>(painter.face.h);
    for (int32_t row = 0; row < painter.face.h; ++row) {
        for (int32_t column = 0; column < painter.face.w; ++column) {
            const std::array<std::uint8_t, 4> texel =
                painter.image.at(painter.face.x + column, painter.face.y + row);
            if (texel[3] == 0) continue;
            ui.add_rect(x + static_cast<float>(column) * step,
                        y + static_cast<float>(row) * down, step, down,
                        UiColour{texel[0], texel[1], texel[2], texel[3]});
        }
    }
    // The box being dragged is one pixel of white round its rectangle: the colour under it stays
    // readable while the drag picks its ends.
    if (painter.boxing) {
        const int32_t x0 = std::min(painter.anchor_x, painter.box_x);
        const int32_t x1 = std::max(painter.anchor_x, painter.box_x);
        const int32_t y0 = std::min(painter.anchor_y, painter.box_y);
        const int32_t y1 = std::max(painter.anchor_y, painter.box_y);
        const float left = x + static_cast<float>(x0 - painter.face.x) * step;
        const float top = y + static_cast<float>(y0 - painter.face.y) * down;
        const float wide = static_cast<float>(x1 - x0 + 1) * step;
        const float tall = static_cast<float>(y1 - y0 + 1) * down;
        const UiColour outline{255, 255, 255, 200};
        ui.add_rect(left, top, wide, 1.0f, outline);
        ui.add_rect(left, top + tall - 1.0f, wide, 1.0f, outline);
        ui.add_rect(left, top, 1.0f, tall, outline);
        ui.add_rect(left + wide - 1.0f, top, 1.0f, tall, outline);
    }
    draw_skin_grid(ui, x, y, side, painter.face.w, grid);
}

bool skin_pointer(SkinPainter& painter, const Window& window, float px, float py, float x, float y,
                  float side) {
    const bool down = window.mouse_down(MouseButton::kLeft);
    int32_t tx = 0;
    int32_t ty = 0;
    const bool on_canvas = skin_texel_at(painter, px, py, x, y, side, tx, ty);
    if (down && !painter.painting) {
        // A press off the canvas is spent here: the page's own buttons keep their own press.
        if (!on_canvas) return false;
        skin_press(painter, tx, ty);
        return true;
    }
    if (down && painter.painting) {
        return on_canvas && skin_drag(painter, tx, ty) > 0;
    }
    if (!down && painter.painting) {
        // A box dragged off the face ends where the face does instead of being dropped, and a
        // press that left the canvas ends the drag at the last texel it touched.
        const int32_t rx = on_canvas ? tx : painter.box_x;
        const int32_t ry = on_canvas ? ty : painter.box_y;
        return skin_release(painter, rx, ry) > 0;
    }
    return false;
}

}  // namespace detail
}  // namespace vk1
