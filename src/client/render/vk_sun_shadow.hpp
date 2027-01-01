#ifndef FARLANDS_VK_SUN_SHADOW_HPP
#define FARLANDS_VK_SUN_SHADOW_HPP

// The sun's shadow map for the god rays: an orthographic depth image of the terrain
// around the camera, redrawn each frame the pass runs.

#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_indirect.hpp"

#include <vulkan/vulkan.h>

#include <string>

namespace vk1 {

class VulkanRenderDevice;

class SunShadow {
public:
    static constexpr uint32_t kSize = 2048;
    static constexpr float kRadius = 192.0f;  // blocks from the camera to the map's edge
    static constexpr float kDepth = 768.0f;   // blocks covered along the sun's direction

    bool create(Context& context, VkDescriptorSetLayout textures,
                VkDescriptorSetLayout environment, const char* shader_dir, std::string& why);
    void destroy();

    // Records the map, outside any render pass. `rows` gets the three rows of the
    // world-to-sun-clip matrix the god rays sample it with.
    void record(VkCommandBuffer cmd, VulkanRenderDevice& device, const float camera[3],
                const float sun[3], float rows[12]);

    [[nodiscard]] VkImageView view() const { return view_; }

private:
    Context* context_ = nullptr;
    IndirectParams params_;
    VkImage image_ = VK_NULL_HANDLE;
    VmaAllocation allocation_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    VkRenderPass pass_ = VK_NULL_HANDLE;
    VkFramebuffer framebuffer_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace vk1

#endif // FARLANDS_VK_SUN_SHADOW_HPP
