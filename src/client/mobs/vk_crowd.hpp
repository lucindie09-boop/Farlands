#ifndef FARLANDS_VK_CROWD_HPP
#define FARLANDS_VK_CROWD_HPP

// -----------------------------------------------------------------------------
// The crowd's numbers, printed: the baked pose tables, the retargeting scales and the
// blend tree.
//
// The bodies themselves cost no file: a mob's parts are triangles in the overlay's one
// batch, and the third-person body is boxes in the same batch, so "many bodies in one
// draw" is the overlay's single indexed draw and not a second pipeline. What a run cannot
// see in a picture is the arithmetic the crowd shares -- the table's amplitudes, the scale
// each track takes on the player's shorter rig, and the weights a blend tree would give
// each clip -- so `--clips-demo` prints those, headless, the way `--skin-demo` prints a
// palette.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace vk1 {
namespace detail {

// `--clips-demo`: the tables, the retargeted tracks and the blend weights at five speeds.
// Returns the process code.
int run_clips_demo();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_CROWD_HPP
