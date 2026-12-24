// The block painter's texel grid, drawn over a face: `render/block_uv_overlay.hpp` is the
// arithmetic, and this is the one call that puts it on a screen.
//
// The game's half is `assets/shaders/block_uv_overlay.gdshader`: one line at every texel edge,
// black at 0.9 alpha, about a pixel and a half thick at any face size. A CPU batch has no
// `fwidth`, so the thickness is the rule's own constant rather than a derivative, which is the
// same line at the sizes a preview card is drawn.

#include "src/client/makers/vk_block_tools.hpp"

#include "render/block_uv_overlay.hpp"
#include "src/client/ui/vk_ui.hpp"

#include <cmath>
#include <cstdint>

namespace vk1 {
namespace detail {

namespace uv = VoxelEngine::block_uv;

namespace {

// The shader's `grid_color`: black, at 0.9. The rule's header carries the width and the line
// positions but not the colour, which is the shader's.
constexpr double kGridAlpha = 0.9;

} // namespace

void draw_block_grid(UiRenderer& ui, float x, float y, float side, int32_t cells) {
    if (cells <= 0 || side <= 0.0f) return;
    const UiColour colour{0, 0, 0, static_cast<uint8_t>(std::lround(kGridAlpha * 255.0))};
    // The rule's own thickness, in pixels: `kLineThickness` is what the shader derives from
    // `fwidth`, and a batch keeps it rather than measuring one.
    const float thick = static_cast<float>(uv::kLineThickness);
    const int32_t lines = uv::line_count(cells);
    for (int32_t i = 0; i < lines; ++i) {
        const float at = static_cast<float>(uv::line_position(i, cells));
        // One line a texel edge: the vertical one, then the horizontal one.
        ui.add_rect(x + at * side, y, thick, side, colour);
        ui.add_rect(x, y + at * side, side, thick, colour);
    }
}

} // namespace detail
} // namespace vk1
