#ifndef FARLANDS_VK_SKY_HPP
#define FARLANDS_VK_SKY_HPP

// -----------------------------------------------------------------------------
// The sky pass: one full-screen triangle drawn BEFORE the world, so the chunks
// cover it and nothing has to sort.
//
// It carries no geometry and no texture. The fragment stage builds the ray from the
// camera's own basis (pushed as three vectors) and runs the game's sky shader over
// it, reading the environment from set 0 -- the same buffer the chunk pipeline reads
// at set 1, bound at a different index by this pipeline's layout.
// -----------------------------------------------------------------------------

#include <vulkan/vulkan.h>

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

    // Records the pass into the frame. `camera` supplies the look direction, its
    // right and its up; the projection's own tangent and the frame's aspect scale the
    // two so a ray built from them is the ray that pixel looks along.
    void draw(VkCommandBuffer cmd, const detail::Camera& camera, VkExtent2D extent,
              VkDescriptorSet environment);

private:
    Context* context_ = nullptr;
    VkDescriptorSetLayout empty_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace vk1

#endif // FARLANDS_VK_SKY_HPP
