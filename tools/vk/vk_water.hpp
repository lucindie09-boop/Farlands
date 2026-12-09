#ifndef FARLANDS_VK_WATER_HPP
#define FARLANDS_VK_WATER_HPP

// -----------------------------------------------------------------------------
// The water pipeline: the game's second world material.
//
// It exists because a liquid is not a solid face. `voxel_shader_water.gdshader` draws
// it with the atlas's own liquid layer drifted by a flow, a shimmer, a sun glint and an
// ALPHA, and Godot puts a material that writes an alpha in its transparent pass. V1's
// device therefore needs a second pipeline and a second material id: one is the mix of
// blend state, the other is which surfaces are recorded with it.
//
// Everything else is the chunk pipeline's: the four vertex streams, set 0 the texture
// array, set 1 the frame environment, and the same 80-byte push constant.
// -----------------------------------------------------------------------------

#include <vulkan/vulkan.h>

namespace vk1 {

class Context;

class WaterPipeline {
public:
    bool create(Context& context, VkDescriptorSetLayout texture_layout,
                VkDescriptorSetLayout environment_layout, const char* shader_dir);
    void destroy();

    void bind(VkCommandBuffer cmd) const;
    [[nodiscard]] VkPipeline pipeline() const { return pipeline_; }
    [[nodiscard]] VkPipelineLayout layout() const { return layout_; }

private:
    Context* context_ = nullptr;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace vk1

#endif // FARLANDS_VK_WATER_HPP
