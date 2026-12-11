#ifndef FARLANDS_VK_SKIN_TOOLS_HPP
#define FARLANDS_VK_SKIN_TOOLS_HPP

// -----------------------------------------------------------------------------
// Brief 44's skin half: the painter's texel grid and the skin maker's page. The rules are
// `render/skin_uv_overlay.hpp` and `ui/skin_maker_page.hpp`; this pair draws the grid and prints
// what the page came out as.
//
// What V1 does not have: the paint pass. The preview's texels are the skin file's own, which V1
// draws and does not edit, so the page's save and load answer and there is no painter behind
// them yet.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace vk1 {

class UiRenderer;

namespace detail {

// The grid over a face drawn at (x, y) with `side` pixels a side: one line a texel edge, in the
// shader's own colour. `on` is the page's switch, and a face with no grid draws nothing.
void draw_skin_grid(UiRenderer& ui, float x, float y, float side, int32_t cells, bool on);

// `--skin-tools-demo`: the grid's numbers, the page's rows, its swatches and its gallery,
// printed with no window and no GPU. Returns the process exit code.
int run_skin_tools_demo();

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_SKIN_TOOLS_HPP
