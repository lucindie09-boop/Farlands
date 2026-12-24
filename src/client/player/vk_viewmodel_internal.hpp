#ifndef FARLANDS_VK_VIEWMODEL_INTERNAL_HPP
#define FARLANDS_VK_VIEWMODEL_INTERNAL_HPP

// The hand's cube, split out of `vk_viewmodel.cpp` at the 500-line cap. The vertex layout is
// the pipeline's: position, normal, uv, face index.

#include "src/client/render/vk_allocator.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>

namespace vk1 {

class Context;

namespace detail {
namespace viewmodel {

// Fills `out` with 36 vertices of 9 floats: pos3, normal3, uv2, face (0 = +Y, 1 = -Y, 2 = side).
void build_cube(float* out);

// The same layout for an item: a thin extruded sprite, every vertex a side face (2), so the
// fragment stage samples the item's one layer and keeps the art's own UVs.
void build_sprite(float* out);

// The arm's box: the cube's own six faces, each with its sleeve island's uv for a skin of
// `atlas_size` texels a side (`ui/arm_sleeve_uv.hpp`). The face index stays 2 (a side), which
// the skin branch does not read.
void build_arm(float* out, int atlas_size);

// One image, one upload, one waited-on submit: the skin atlas is built once (white at
// create, the player's skin when the run hands it over). The shape is `vk_ui_device.cpp`'s
// own, which is where the HUD's two images come from. Moved here from
// `vk_viewmodel_setup.cpp` at the 500-line cap.
[[nodiscard]] bool upload_skin_image(Context& context, int32_t width, int32_t height,
                                     const uint8_t* pixels, VkImage& image,
                                     VmaAllocation& allocation, VkImageView& view);

// The hand's pipeline: no depth, dynamic viewport and scissor, one 96-byte push
// constant. `cull_mode` is the shader's own `cull_back` for the meshes that honour it.
// Split out of `vk_viewmodel.cpp` at the 500-line cap; the state is the same.
// `samples` is the scene pass's count: a pipeline is built for the pass's multisample state as
// well as for the pass itself, so the hand follows an MSAA change with everything else.
[[nodiscard]] VkPipeline create_pipeline(VkDevice device, VkPipelineCache cache,
                                         VkPipelineLayout layout, VkRenderPass pass,
                                         VkShaderModule vert, VkShaderModule frag,
                                         VkSampleCountFlagBits samples, bool depth_test,
                                         VkCullModeFlagBits cull_mode);

} // namespace viewmodel
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_VIEWMODEL_INTERNAL_HPP
