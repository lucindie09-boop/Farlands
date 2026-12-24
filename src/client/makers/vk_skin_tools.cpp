// Brief 44's skin half: the painter's texel grid, drawn on the HUD. The rules are
// `render/skin_uv_overlay.hpp` (the grid) and `ui/skin_maker_page.hpp` (the page's rows,
// swatches and gallery); this file only draws the grid. The print half -- the page's rows,
// swatches and one stroke with each paint tool -- is `--skin-tools-demo`, a probe in
// src/client/probes/vk_skin_tools_demo.cpp, with no window and no GPU.

#include "src/client/makers/vk_skin_tools.hpp"

#include "render/skin_uv_overlay.hpp"
#include "src/client/ui/vk_ui.hpp"

#include <cmath>
#include <cstdint>

namespace vk1 {
namespace detail {

namespace uv = VoxelEngine::skin_uv;

void draw_skin_grid(UiRenderer& ui, float x, float y, float side, int32_t cells, bool on) {
    if (!on || cells <= 0 || side <= 0.0f) return;
    // The shader's own colour, with its alpha as the byte the HUD takes.
    const UiColour colour{0, 0, 0, static_cast<uint8_t>(std::lround(uv::kGridAlpha * 255.0))};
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

}  // namespace detail
}  // namespace vk1
