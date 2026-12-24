#ifndef FARLANDS_RENDER_SKIN_UV_OVERLAY_HPP
#define FARLANDS_RENDER_SKIN_UV_OVERLAY_HPP

// -----------------------------------------------------------------------------
// The skin painter's texel grid, as arithmetic: which cell a uv falls in, which part of the
// body that cell belongs to, and how strong a grid line is.
//
// The game's `assets/shaders/skin_uv_overlay.gdshader` draws a box around every skin pixel on
// the maker's preview. The uv is multiplied by the cell count (64, one a texel of the 64x64
// atlas), the signed distance to the nearest texel edge is `abs(fract(uv - 0.5) - 0.5)`, and the
// line's width comes from the screen-space derivative (`fwidth`) times a thickness in pixels, so
// the grid stays about a pixel and a half thick however large the face is drawn.
//
// A CPU caller has no `fwidth`, so the width is a parameter here and a caller measures it from
// its own scale. The port draws the grid as lines in the HUD (`src/client/makers/vk_skin_tools.cpp`);
// V1 has no shader for it, because the maker's preview is the head's front face drawn flat.
//
// The atlas layout is `core/skin_pixels.hpp`'s: the head's front at 8,8, the body's at 20,20,
// an arm's at 44,20 and a leg's at 4,20, all in the 64-wide layout.
// -----------------------------------------------------------------------------

#include "core/skin_pixels.hpp"

#include <cmath>
#include <cstdint>

namespace VoxelEngine::skin_uv {

// The atlas is 64x64, so the grid has a line at every sixty-fourth and one at each edge.
inline constexpr int32_t kAtlasSize = farlands::skin::kLayoutSize;
inline constexpr int32_t kCells = kAtlasSize;
// The shader's own line thickness, in screen pixels, and its own colour.
inline constexpr double kLineThickness = 1.5;
inline constexpr double kGridRed = 0.0;
inline constexpr double kGridGreen = 0.0;
inline constexpr double kGridBlue = 0.0;
inline constexpr double kGridAlpha = 0.9;

// One texel of the atlas: its column and row, both 0..63.
struct Cell {
    int32_t x = 0;
    int32_t y = 0;
};

// The grid's lines a side: one at every texel edge, so `cells + 1`, because 0.0 and 1.0 are both
// lines.
[[nodiscard]] inline int32_t line_count(int32_t cells) {
    return cells < 0 ? 0 : cells + 1;
}

// The `index`-th line, as a u: `index / cells`. A count past the last line answers 1.0 rather
// than a u beyond the atlas.
[[nodiscard]] inline double line_position(int32_t index, int32_t cells) {
    if (cells <= 0 || index <= 0) return 0.0;
    if (index >= line_count(cells)) return 1.0;
    return static_cast<double>(index) / static_cast<double>(cells);
}

// The distance from a u to the nearest line, in texel units: the shader's own
// `abs(fract(u * cells - 0.5) - 0.5)`. Zero on a line, a half at the middle of a texel.
[[nodiscard]] inline double distance_to_line(double u, int32_t cells) {
    if (cells <= 0) return 0.0;
    const double scaled = u * static_cast<double>(cells);
    const double fraction = scaled - std::floor(scaled);
    const double to_next = 1.0 - fraction;
    return fraction < to_next ? fraction : to_next;
}

// One line's alpha: the shader's `1 - smoothstep(0, width, distance)`. A width of zero would
// divide by zero, so a caller with nothing measured yet gets a full-strength line.
[[nodiscard]] inline double line_alpha(double distance, double width) {
    if (!(width > 0.0)) return 1.0;
    double t = distance / width;
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    return 1.0 - t * t * (3.0 - 2.0 * t);
}

// The screen-space width the shader derives from `fwidth`: a caller passes the atlas uv one
// pixel covers, and the line keeps its thickness in pixels. The atlas uv is already scaled by
// the cell count, which is why the cells are a factor here.
[[nodiscard]] inline double width_from_derivative(double uv_per_pixel, int32_t cells,
                                                  double thickness = kLineThickness) {
    const double width = std::fabs(uv_per_pixel) * static_cast<double>(cells) * thickness;
    return width < 0.0001 ? 0.0001 : width;
}

// The cell a uv falls in. A uv outside 0..1 is clamped to the atlas's own edge rather than
// answered with a cell that does not exist: a face's uv can land exactly on 1.0.
[[nodiscard]] inline Cell cell_of(double u, double v, int32_t cells = kCells) {
    const int32_t last = cells > 0 ? cells - 1 : 0;
    const auto index = [last](double value) {
        if (!(value > 0.0)) return 0;
        const int32_t cell = static_cast<int32_t>(std::floor(value * static_cast<double>(last + 1)));
        return cell > last ? last : cell;
    };
    return Cell{index(u), index(v)};
}

// A face's local uv as the atlas uv the grid is measured in: the rect's own corner plus the
// local span. The head's front face at local 0,0 is atlas 8,8, and at 1,1 it is 16,16.
[[nodiscard]] inline double atlas_u(const farlands::skin::Rect& rect, double local_u) {
    return (static_cast<double>(rect.x) + local_u * static_cast<double>(rect.w)) /
           static_cast<double>(kAtlasSize);
}

[[nodiscard]] inline double atlas_v(const farlands::skin::Rect& rect, double local_v) {
    return (static_cast<double>(rect.y) + local_v * static_cast<double>(rect.h)) /
           static_cast<double>(kAtlasSize);
}

// The part of the body a cell belongs to, by the atlas's own rectangles. The head's top is
// checked before its front because the two share a column, and anything outside every rectangle
// is `unpainted`: the atlas has room for faces V1's box body does not draw.
[[nodiscard]] inline const char* region_of(int32_t x, int32_t y) {
    const auto inside = [x, y](const farlands::skin::Rect& rect) {
        return x >= rect.x && y >= rect.y && x < rect.x + rect.w && y < rect.y + rect.h;
    };
    if (inside(farlands::skin::kHeadTop)) return "head top";
    if (inside(farlands::skin::kHeadFront)) return "head";
    if (inside(farlands::skin::kBodyFront)) return "body";
    if (inside(farlands::skin::kArmFront)) return "arm";
    if (inside(farlands::skin::kLegFront)) return "leg";
    return "unpainted";
}

// The cell's own index in the atlas, row by row: what a painter's undo stack names a texel by.
[[nodiscard]] inline int32_t texel_index(const Cell& cell, int32_t cells = kCells) {
    if (cells <= 0) return 0;
    return cell.y * cells + cell.x;
}

}  // namespace VoxelEngine::skin_uv

#endif  // FARLANDS_RENDER_SKIN_UV_OVERLAY_HPP
