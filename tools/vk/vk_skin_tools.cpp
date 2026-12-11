// Brief 44's skin half: the painter's texel grid and the skin maker's page, drawn and printed.
//
// The rules are `render/skin_uv_overlay.hpp` (the grid) and `ui/skin_maker_page.hpp` (the page's
// rows, swatches and gallery); this file only draws the grid on the HUD and says what the page
// came out as. `--skin-tools-demo` runs it with no window and no GPU.

#include "tools/vk/vk_skin_tools.hpp"

#include "render/skin_uv_overlay.hpp"
#include "tools/vk/vk_ui.hpp"
#include "ui/skin_maker_page.hpp"

#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {

namespace uv = VoxelEngine::skin_uv;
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
    // The one thing the page cannot do, said rather than left out.
    std::printf("[v1] skin page: the paint pass is not in this build -- V1 draws the skin's own "
                "texels and does not edit them\n");
    std::fflush(stdout);
    return 0;
}

}  // namespace detail
}  // namespace vk1
