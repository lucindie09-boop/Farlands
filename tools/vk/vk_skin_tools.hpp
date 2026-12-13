#ifndef FARLANDS_VK_SKIN_TOOLS_HPP
#define FARLANDS_VK_SKIN_TOOLS_HPP

// -----------------------------------------------------------------------------
// Brief 44's skin half: the painter's texel grid and the skin maker's page. The rules are
// `render/skin_uv_overlay.hpp` and `ui/skin_maker_page.hpp`; this pair draws the grid and prints
// what the page came out as.
//
// The paint pass is beside this pair: `vk_skin_paint.cpp` holds the run's image, the tool, the
// colour and the undo stack, and `render/skin_paint.hpp` is the rule. `--skin-tools-demo` paints
// a stroke with each tool and prints what each one changed.
//
// What the pass still needs is a page: V1 has no Skin Maker screen to put the canvas on, so the
// canvas and its pointer are ready and nothing draws them yet.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace vk1 {
namespace detail {

class UiRenderer;

// The grid over a face drawn at (x, y) with `side` pixels a side: one line a texel edge, in the
// shader's own colour. `on` is the page's switch, and a face with no grid draws nothing.
void draw_skin_grid(UiRenderer& ui, float x, float y, float side, int32_t cells, bool on);

// `--skin-tools-demo`: the grid's numbers, the page's rows, its swatches and its gallery,
// printed with no window and no GPU. Returns the process exit code.
int run_skin_tools_demo();

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_SKIN_TOOLS_HPP
