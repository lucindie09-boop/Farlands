#ifndef FARLANDS_RENDER_BLOCK_UV_OVERLAY_HPP
#define FARLANDS_RENDER_BLOCK_UV_OVERLAY_HPP

// -----------------------------------------------------------------------------
// The block painter's texel grid, as arithmetic: where a face's lines are, how far a point is
// from the nearest one, and how strong the line is.
//
// The game's `assets/shaders/block_uv_overlay.gdshader` draws a box around every block pixel on
// the maker's preview: the uv is multiplied by the cell count, the signed distance to the nearest
// texel edge is `abs(fract(uv - 0.5) - 0.5)`, and the line's width comes from the screen-space
// derivative (`fwidth`), so the grid stays about a pixel and a half thick at any face size.
//
// A CPU caller has no `fwidth`, so the width is a parameter here and the width a caller measures
// comes from its own scale. The port draws the grid as lines in the overlay
// (`src/client/makers/vk_block_tools.cpp`); V1 has no shader for it, because the maker's page is drawn
// flat and the preview cube is the gallery's.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstdint>

namespace VoxelEngine::block_uv {

// A block texture is 16x16, so the grid has a line at every sixteenth and one at each edge.
inline constexpr int32_t kCells = 16;
// The shader's own line thickness, in screen pixels.
inline constexpr double kLineThickness = 1.5;

// The grid's lines a side: cells + 1, because the edge at 0.0 and the edge at 1.0 are both
// lines. The shader puts a line at every integer uv and there are `cells` of them plus the last
// edge, which is the same count.
[[nodiscard]] inline int32_t line_count(int32_t cells) {
    return cells < 0 ? 0 : cells + 1;
}

// The `index`-th line, as a u: `index / cells`. A count past the last line answers 1.0 rather
// than a u beyond the face.
[[nodiscard]] inline double line_position(int32_t index, int32_t cells) {
    if (cells <= 0 || index <= 0) return 0.0;
    if (index >= line_count(cells)) return 1.0;
    return static_cast<double>(index) / static_cast<double>(cells);
}

// The distance from a u to the nearest line, in texel units: the shader's own
// `abs(fract(uv - 0.5) - 0.5)` after the uv was scaled by the cell count. Zero on a line, and a
// half at the middle of a texel.
[[nodiscard]] inline double distance_to_line(double u, int32_t cells) {
    if (cells <= 0) return 0.0;
    const double scaled = u * static_cast<double>(cells);
    const double fraction = scaled - std::floor(scaled);
    const double to_next = 1.0 - fraction;
    return fraction < to_next ? fraction : to_next;
}

// One line's alpha: the shader's `1 - smoothstep(0, width, distance)`. A width of zero would
// divide by zero, so a caller with nothing measured yet gets a full-strength line and the grid
// still shows.
[[nodiscard]] inline double line_alpha(double distance, double width) {
    if (!(width > 0.0)) return 1.0;
    double t = distance / width;
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    return 1.0 - t * t * (3.0 - 2.0 * t);
}

// The screen-space width the shader derives from `fwidth`: a caller with the face's pixel width
// passes the uv span one pixel covers, and the line keeps its thickness in pixels.
[[nodiscard]] inline double width_from_derivative(double uv_per_pixel, double thickness = kLineThickness) {
    const double width = std::fabs(uv_per_pixel) * thickness;
    return width < 0.0001 ? 0.0001 : width;
}

}  // namespace VoxelEngine::block_uv

#endif  // FARLANDS_RENDER_BLOCK_UV_OVERLAY_HPP
