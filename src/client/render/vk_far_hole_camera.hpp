#ifndef FARLANDS_VK_FAR_HOLE_CAMERA_HPP
#define FARLANDS_VK_FAR_HOLE_CAMERA_HPP

// -----------------------------------------------------------------------------
// The camera the mesh layer takes: `mesh/mesh_far_holes.hpp`'s `FarHoleCamera`, built from
// V1's own camera.
//
// The game's half is `far_hole_camera.hpp`, which asks the engine for the camera's
// `affine_inverse()` and the projection's `inverse()`. V1 has neither, so the two are built
// here: the basis is orthonormal, so its inverse is its transpose, and the projection's
// inverse is the one 4x4 inversion in the tool. The struct itself is the engine-free one,
// unchanged, so the far-hole diagnostic reads the same numbers from either renderer.
// -----------------------------------------------------------------------------

#include "mesh/mesh_far_holes.hpp"
#include "src/client/render/vk_scene.hpp"

#include <vulkan/vulkan.h>

namespace vk1 {
namespace detail {

// The camera at `camera`'s pose, for a viewport of `extent` pixels. The projection is the
// same one `view_projection` builds, so a ray the diagnostic casts lands where the frame
// draws it.
[[nodiscard]] VoxelEngine::FarHoleCamera far_hole_camera(const Camera& camera, VkExtent2D extent);

// `--far-hole-demo`: builds the camera at a known pose, multiplies the projection by its
// inverse and prints how far the product is from the identity, then projects a point and
// takes it back. A run with no window, because what is being proved is arithmetic.
int run_far_hole_demo();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_FAR_HOLE_CAMERA_HPP
