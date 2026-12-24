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
// Everything else is the chunk pipeline's: the four vertex streams pulled the
// same way through set 2's parameter block, set 0 the texture array and set 1
// the frame environment, with no push constant and no vertex input state.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_scene_pass.hpp"
#include <vulkan/vulkan.h>

#include <string>

namespace vk1 {

class Context;

class WaterPipeline {
public:
    bool create(Context& context, VkDescriptorSetLayout texture_layout,
                VkDescriptorSetLayout environment_layout,
                VkDescriptorSetLayout params_layout, const char* shader_dir);
    void destroy();

    // See ChunkPipeline::sync_scene_pass: the pipeline object follows the scene pass, and
    // nothing else in this class names one.
    void sync_scene_pass(VkRenderPass pass, uint64_t generation);

    void bind(VkCommandBuffer cmd) const;
    [[nodiscard]] VkPipeline pipeline() const { return pipeline_; }
    [[nodiscard]] VkPipelineLayout layout() const { return layout_; }

private:
    bool build_pipeline(VkRenderPass pass);

    Context* context_ = nullptr;
    VkDescriptorSetLayout texture_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout environment_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout params_layout_ = VK_NULL_HANDLE;
    std::string shader_dir_;
    detail::ScenePassStamp stamp_{};
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace vk1

#endif // FARLANDS_VK_WATER_HPP
