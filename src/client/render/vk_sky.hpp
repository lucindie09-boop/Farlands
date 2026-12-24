#ifndef FARLANDS_VK_SKY_HPP
#define FARLANDS_VK_SKY_HPP

// -----------------------------------------------------------------------------
// The sky pass: one full-screen triangle drawn BEFORE the world, so the chunks
// cover it and nothing has to sort.
//
// It carries no geometry. The fragment stage builds the ray from the camera's own basis (pushed
// as three vectors) and runs the game's sky shader over it. Set 0 is the sky's own two images --
// `assets/textures/atmosphere/sun.png`, which the game draws the sun and the moon with, and
// `north_star.png`, which it draws every star with -- and set 1 the environment, the same buffer
// the chunk pipeline reads.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_scene_pass.hpp"
#include <vulkan/vulkan.h>

#include <string>

namespace vk1 {

class Context;
namespace detail {
struct Camera;
}

class SkyPass {
public:
    // `environment_layout` is the frame environment's set layout (vk_environment.hpp);
    // this pipeline binds it at index 0.
    bool create(Context& context, VkDescriptorSetLayout environment_layout, const char* shader_dir);
    void destroy();

    // Follows the scene pass (see ChunkPipeline::sync_scene_pass): the sky is the first pass of
    // the frame, so a stale handle here is the first one a rebuilt pass would draw with.
    void sync_scene_pass(VkRenderPass pass, uint64_t generation);

    // Records the pass into the frame. `camera` supplies the look direction, its
    // right and its up; the projection's own tangent and the frame's aspect scale the
    // two so a ray built from them is the ray that pixel looks along.
    void draw(VkCommandBuffer cmd, const detail::Camera& camera, VkExtent2D extent,
              VkDescriptorSet environment);

private:
    // The two images, their samplers and the set that carries them. Built once with the
    // pipeline; a file that does not decode becomes one white texel, so the binding is always
    // one the shader may read.
    bool build_textures(Context& context);
    // The pipeline object alone, against `pass`: the images, the set and the layout do not
    // name a render pass and are not rebuilt with it.
    bool build_pipeline(VkRenderPass pass);

    Context* context_ = nullptr;
    VkDescriptorSetLayout environment_layout_ = VK_NULL_HANDLE;
    std::string shader_dir_;
    detail::ScenePassStamp stamp_{};
    VkDescriptorSetLayout texture_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
    VkImage sun_image_ = VK_NULL_HANDLE;
    VmaAllocation sun_allocation_ = VK_NULL_HANDLE;
    VkImageView sun_view_ = VK_NULL_HANDLE;
    VkSampler sun_sampler_ = VK_NULL_HANDLE;
    VkImage star_image_ = VK_NULL_HANDLE;
    VmaAllocation star_allocation_ = VK_NULL_HANDLE;
    VkImageView star_view_ = VK_NULL_HANDLE;
    VkSampler star_sampler_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace vk1

#endif // FARLANDS_VK_SKY_HPP
