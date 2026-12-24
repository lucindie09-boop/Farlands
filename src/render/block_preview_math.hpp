#ifndef FARLANDS_RENDER_BLOCK_PREVIEW_MATH_HPP
#define FARLANDS_RENDER_BLOCK_PREVIEW_MATH_HPP

// -----------------------------------------------------------------------------
// The block maker's preview cube, without a viewport: the orbit a drag makes, the zoom it is
// held between, the texel a pointer sits on, and the cell a block takes in the gallery.
//
// The game's preview (`src/godot_bindings/block_preview.cpp`) is a SubViewport with a unit cube
// scaled to 12 units, a 16x16 block texture on every face, right-drag zoom held between 12 and
// 40 by a quarter a step, and a left drag on empty space that orbits it. A face is found by
// raycasting the cube's triangles, so the hit's UV corners say which texels a fill paints; the
// texel itself is a sixteenth of the face.
//
// V1 has no maker viewport: `src/client/makers/vk_block_tools.cpp` draws the gallery's cubes in the
// overlay and the painter's page is data (`src/ui/block_maker_page.hpp`). This header is the
// arithmetic both sides need, so a test can pin the clamp and the cell and no window is needed.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstdint>

namespace VoxelEngine::block_preview {

// The zoom the game's preview is held between, and how much one step moves it. The cube's side
// is in the preview's own units, and 12 is the mid-point the maker opens at.
inline constexpr double kZoomMin = 12.0;
inline constexpr double kZoomMax = 40.0;
inline constexpr double kZoomStep = 0.25;
// A block texture is 16x16 and every face maps onto the same 0..1 space.
inline constexpr int32_t kAtlas = 16;
// The pitch a drag is held inside, so the cube never turns over and the painter's face stops
// being the one under the pointer.
inline constexpr double kPitchLimit = 89.0;
// Degrees a dragged pixel turns the cube.
inline constexpr double kDegreesPerPixel = 0.4;

// Where the cube is turned to: a yaw that wraps and a pitch that does not.
struct Orbit {
    double yaw = 0.0;
    double pitch = 0.0;
};

// One drag step. The yaw is wrapped into 0..360 so a long drag cannot drift into a number the
// shader has to argue with, and the pitch is clamped to the limit above.
[[nodiscard]] inline Orbit drag(const Orbit& from, double dx, double dy,
                                double degrees_per_pixel = kDegreesPerPixel) {
    Orbit next;
    next.yaw = std::fmod(from.yaw + dx * degrees_per_pixel, 360.0);
    if (next.yaw < 0.0) next.yaw += 360.0;
    next.pitch = from.pitch + dy * degrees_per_pixel;
    if (next.pitch > kPitchLimit) next.pitch = kPitchLimit;
    if (next.pitch < -kPitchLimit) next.pitch = -kPitchLimit;
    return next;
}

// One zoom step, in or out, held between the game's own two ends. `steps` is positive to zoom
// in; the answer is the cube's side in preview units.
[[nodiscard]] inline double zoom(double side, double steps) {
    const double wanted = side + steps * kZoomStep;
    if (wanted < kZoomMin) return kZoomMin;
    if (wanted > kZoomMax) return kZoomMax;
    return wanted;
}

// The texel of a face a UV falls in: floor, and held inside the sheet, because a face's uv can
// arrive as exactly 1.0 on its far edge and there is no texel 16.
[[nodiscard]] inline int32_t texel_of(double uv) {
    int32_t texel = static_cast<int32_t>(std::floor(uv * static_cast<double>(kAtlas)));
    if (texel < 0) texel = 0;
    if (texel > kAtlas - 1) texel = kAtlas - 1;
    return texel;
}

// A cell of the gallery: the gallery is a grid of square tiles, `columns` across, a `gap`
// between them. The cell's top-left corner is what a caller draws at.
struct Cell {
    int32_t x = 0;
    int32_t y = 0;
};

[[nodiscard]] inline Cell gallery_cell(int32_t index, int32_t columns, int32_t side, int32_t gap) {
    Cell cell;
    if (index < 0 || columns <= 0) return cell;
    const int32_t stride = side + gap;
    cell.x = (index % columns) * stride;
    cell.y = (index / columns) * stride;
    return cell;
}

// How many columns the gallery fits: as many tiles as the width holds, and never zero, because a
// page narrower than one tile still shows one column and scrolls.
[[nodiscard]] inline int32_t gallery_columns(int32_t width, int32_t side, int32_t gap) {
    if (side <= 0) return 1;
    const int32_t stride = side + gap;
    if (stride <= 0) return 1;
    const int32_t columns = width / stride;
    return columns < 1 ? 1 : columns;
}

}  // namespace VoxelEngine::block_preview

#endif  // FARLANDS_RENDER_BLOCK_PREVIEW_MATH_HPP
