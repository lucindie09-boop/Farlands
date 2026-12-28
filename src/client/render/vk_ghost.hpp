#ifndef FARLANDS_VK_GHOST_HPP
#define FARLANDS_VK_GHOST_HPP

// -----------------------------------------------------------------------------
// A build's ghost in the world: the volume a paste or a wand would write.
//
// A ghost drawn as block meshes would show one cell of the build's own art each. V1 has no
// per-cell colour to draw, so the ghost is the cells themselves: one thin wire box a cell while
// the volume is small enough to read as cells, and the volume's single box when it is not (a
// church is 20,280 cells in its box, and one box a cell would be the frame's whole cost).
//
// `kGhostMaxCells` is the line between the two. Both callers draw the same box the plan
// reports, so the ghost and the counters cannot disagree about the volume.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "src/client/render/vk_overlay.hpp"

#include <cstdint>

namespace vk1 {
namespace detail {

// 512 cells is 73,728 vertices, which the overlay's buffer takes without a reallocation; past
// that the box is the honest answer rather than a coarser drawing of the same cells.
inline constexpr int64_t kGhostMaxCells = 512;

// `x0..x1` and the rest are inclusive cell coordinates.
inline void draw_cell_ghost(Overlay& overlay, int32_t x0, int32_t y0, int32_t z0, int32_t x1,
                            int32_t y1, int32_t z1, const float colour[3]) {
    if (x1 < x0 || y1 < y0 || z1 < z0) {
        return;
    }
    const int64_t cells = static_cast<int64_t>(x1 - x0 + 1) * static_cast<int64_t>(y1 - y0 + 1) *
                          static_cast<int64_t>(z1 - z0 + 1);
    if (cells <= kGhostMaxCells) {
        for (int32_t x = x0; x <= x1; ++x) {
            for (int32_t y = y0; y <= y1; ++y) {
                for (int32_t z = z0; z <= z1; ++z) {
                    overlay.add_box_outline(
                        farlands::Vec3{static_cast<float>(x), static_cast<float>(y),
                                       static_cast<float>(z)},
                        farlands::Vec3{static_cast<float>(x + 1), static_cast<float>(y + 1),
                                       static_cast<float>(z + 1)},
                        colour, 0.02f);
                }
            }
        }
        return;
    }
    overlay.add_box_outline(
        farlands::Vec3{static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(z0)},
        farlands::Vec3{static_cast<float>(x1 + 1), static_cast<float>(y1 + 1),
                       static_cast<float>(z1 + 1)},
        colour, 0.05f);
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_GHOST_HPP
