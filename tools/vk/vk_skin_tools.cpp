// Brief 44's skin half: the painter's texel grid and the skin maker's page, drawn and printed.
//
// The rules are `render/skin_uv_overlay.hpp` (the grid) and `ui/skin_maker_page.hpp` (the page's
// rows, swatches and gallery); this file only draws the grid on the HUD and says what the page
// came out as. `--skin-tools-demo` runs it with no window and no GPU.

#include "tools/vk/vk_skin_tools.hpp"

#include "render/skin_uv_overlay.hpp"
#include "tools/vk/vk_skin.hpp"
#include "tools/vk/vk_skin_paint.hpp"
#include "tools/vk/vk_ui.hpp"
#include "ui/skin_maker_page.hpp"

#include <array>
#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {

namespace uv = VoxelEngine::skin_uv;
namespace paint = VoxelEngine::skin_paint;
namespace page = farlands::ui::skin_maker;

void draw_skin_grid(UiRenderer& ui, float x, float y, float side, int32_t cells, bool on) {
    if (!on || cells <= 0 || side <= 0.0f) return;
    // The shader's own colour, with its alpha as the byte the HUD takes.
    const UiColour colour{0, 0, 0, static_cast<uint8_t>(uv::kGridAlpha * 255.0 + 0.5)};
    const int32_t lines = uv::line_count(cells);
    const float step = side / static_cast<float>(cells);
    for (int32_t i = 0; i < lines; ++i) {
        // One line a texel edge, a pixel wide: the vertical one, then the horizontal one.
        const float at = x + step * static_cast<float>(i);
        ui.add_rect(at, y, 1.0f, side, colour);
        const float down = y + step * static_cast<float>(i);
        ui.add_rect(x, down, side, 1.0f, colour);
    }
}

int run_skin_tools_demo() {
    // --- the grid -------------------------------------------------------------
    std::printf("[v1] skin overlay: %d cells a side, %d lines, %.1f px thick, colour "
                "%.0f,%.0f,%.0f,%.2f\n",
                uv::kCells, uv::line_count(uv::kCells), uv::kLineThickness, uv::kGridRed,
                uv::kGridGreen, uv::kGridBlue, uv::kGridAlpha);
    const uv::Cell head = uv::cell_of(0.125, 0.125);
    const uv::Cell middle = uv::cell_of(0.5, 0.5);
    std::printf("[v1] skin overlay: uv 0.125,0.125 is cell %d,%d '%s'; 0.500,0.500 is cell %d,%d "
                "'%s'\n",
                head.x, head.y, uv::region_of(head.x, head.y), middle.x, middle.y,
                uv::region_of(middle.x, middle.y));
    // One point on a line and one in the middle of a texel, with the width a face 8 texels wide
    // drawn 128 pixels across gives them.
    const double on_line = uv::distance_to_line(0.125, uv::kCells);
    const double mid_texel = uv::distance_to_line(0.125 + 0.5 / uv::kCells, uv::kCells);
    const double width = uv::width_from_derivative(1.0 / 128.0, uv::kCells);
    std::printf("[v1] skin overlay: on a line %.2f (alpha %.2f); mid-texel %.2f (alpha %.2f at "
                "%.2f texels wide)\n",
                on_line, uv::line_alpha(on_line, width), mid_texel,
                uv::line_alpha(mid_texel, width), width);
    // The head's front face, in the atlas uv the grid is measured in.
    std::printf("[v1] skin overlay: the head's front runs %.3f,%.3f to %.3f,%.3f\n",
                uv::atlas_u(farlands::skin::kHeadFront, 0.0),
                uv::atlas_v(farlands::skin::kHeadFront, 0.0),
                uv::atlas_u(farlands::skin::kHeadFront, 1.0),
                uv::atlas_v(farlands::skin::kHeadFront, 1.0));

    // --- the page -------------------------------------------------------------
    std::printf("[v1] skin page: %d rows -- ", page::kRowCount);
    const page::Row* rows = page::rows();
    for (int32_t i = 0; i < page::kRowCount; ++i) {
        std::printf("%s%s", rows[i].label, i + 1 < page::kRowCount ? ", " : "\n");
    }
    const page::Swatch* swatches = page::swatches();
    const page::Swatch* skin = page::swatch_for("skin");
    std::printf("[v1] skin page: %d swatches, first '%s' %d,%d,%d; 'skin' is %d,%d,%d\n",
                page::kSwatchCount, swatches[0].name, static_cast<int>(swatches[0].r),
                static_cast<int>(swatches[0].g), static_cast<int>(swatches[0].b),
                static_cast<int>(skin->r), static_cast<int>(skin->g), static_cast<int>(skin->b));
    const char* saved[] = {"skin", "myskin"};
    std::printf("[v1] skin page: gallery %d columns of 24-unit tiles; 'skin' %s, 'nope' %s\n",
                page::gallery_columns(320),
                page::pick_of("skin", saved, 2) == page::Pick::kLoad ? "loads" : "is missing",
                page::pick_of("nope", saved, 2) == page::Pick::kLoad ? "loads" : "is missing");
    // --- the paint pass -------------------------------------------------------
    // Every tool, on the run's own skin, with the swatch the page would paint in. The canvas is
    // the head's front face, which is the part V1 draws.
    const BodySkin body = load_body_skin("skin");
    const page::Swatch* skin_swatch = page::swatch_for("skin");
    const page::Swatch* hair_swatch = page::swatch_for("hair");
    const std::array<std::uint8_t, 4> skin_colour{skin_swatch->r, skin_swatch->g, skin_swatch->b,
                                                  255};
    const std::array<std::uint8_t, 4> hair_colour{hair_swatch->r, hair_swatch->g, hair_swatch->b,
                                                  255};
    SkinPainter painter = make_skin_painter(body.image, skin_colour);
    std::printf("[v1] skin paint: canvas head front %dx%d at %d,%d of a %dx%d image, tools %s, "
                "%s and %s\n",
                painter.face.w, painter.face.h, painter.face.x, painter.face.y, painter.image.width,
                painter.image.height, paint::tool_name(paint::Tool::kDraw),
                paint::tool_name(paint::Tool::kFill), paint::tool_name(paint::Tool::kBox));

    // DRAW: a press, a drag of three texels, and the release. One stroke, one undo step.
    const int32_t press_texels = skin_press(painter, 9, 9);
    const int32_t drag_texels = skin_drag(painter, 12, 9);
    skin_release(painter, 12, 9);
    std::printf("[v1] skin paint: draw radius %d painted %d texels in %d stroke, undo depth %d\n",
                painter.radius, press_texels + drag_texels, painter.strokes, painter.history.depth());

    // BOX: three texels by two, in the next swatch, so the two tools' work can be told apart.
    cycle_skin_tool(painter);
    cycle_skin_tool(painter);
    painter.colour = hair_colour;
    skin_press(painter, 9, 12);
    skin_drag(painter, 11, 13);
    const int32_t box_texels = skin_release(painter, 11, 13);
    std::printf("[v1] skin paint: box %dx%d painted %d texels, undo depth %d\n", 3, 2, box_texels,
                painter.history.depth());

    // FILL: the whole face the canvas shows, in the skin swatch again. Two presses: box -> draw
    // -> fill, which is the page's own button in its order.
    cycle_skin_tool(painter);
    cycle_skin_tool(painter);
    painter.colour = skin_colour;
    const int32_t fill_texels = skin_press(painter, 10, 10);
    skin_release(painter, 10, 10);
    const std::array<std::uint8_t, 4> corner = painter.image.at(painter.face.x, painter.face.y);
    std::printf("[v1] skin paint: fill painted %d texels of the face, corner now %u,%u,%u,%u, "
                "undo depth %d\n",
                fill_texels, corner[0], corner[1], corner[2], corner[3], painter.history.depth());

    // UNDO: the fill goes, one step back to the box's texels.
    const bool undone = skin_undo(painter);
    const std::array<std::uint8_t, 4> back = painter.image.at(painter.face.x, painter.face.y);
    std::printf("[v1] skin paint: undo %s, corner back to %u,%u,%u,%u, undo depth %d\n",
                undone ? "restored the fill" : "had nothing to restore", back[0], back[1], back[2],
                back[3], painter.history.depth());
    // The palette the body wears is read off the painted image, so an edit reaches the body.
    const farlands::skin::Palette painted_palette = skin_palette(painter);
    std::printf("[v1] skin paint: palette head %u,%u,%u after the edits, %d strokes held\n",
                painted_palette.head[0], painted_palette.head[1], painted_palette.head[2],
                painter.history.depth());
    std::fflush(stdout);
    return 0;
}

}  // namespace detail
}  // namespace vk1
