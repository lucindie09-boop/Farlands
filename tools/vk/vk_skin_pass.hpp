#ifndef FARLANDS_VK_SKIN_PASS_HPP
#define FARLANDS_VK_SKIN_PASS_HPP

// Textured bodies: the player's boxes, the goblins' triangles and what they hold.
//
// One pipeline, one vertex buffer and one descriptor set. The set has two arrays: the skin
// atlas (one layer per body's PNG, nearest sampled) and the world's block array, so a held
// block or an item sprite is textured by the same draw. A vertex says which array it reads
// with `source`: 0 skin, 1 block, 2 a plain colour (the palette a face falls back to).
//
// The pipeline writes depth and culls nothing, so a box's far faces are hidden by its near
// ones instead of painting over them. That is the fix for the old flat overlay path.

#include "core/base_types.hpp"
#include "core/skin_manager.hpp"
#include "tools/vk/vk_allocator.hpp"
#include "tools/vk/vk_scene_pass.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <vector>

namespace vk1 {
class Context;

class SkinPass {
public:
    // `block_view` and `block_sampler` are the world's array, already built.
    bool create(Context& context, VkImageView block_view, VkSampler block_sampler,
                const char* shader_dir);
    void destroy();

    // A skin image added to the array. Layers are stable once given out; a new image rebuilds
    // the array image. The player registers once and each mob model once, so this is a startup
    // cost and not a per-frame one.
    int32_t register_skin(const farlands::skin::Image& image);

    // One frame's geometry. `clear` starts it empty.
    void begin();
    void add_quad(const farlands::Vec3& a, const farlands::Vec3& b, const farlands::Vec3& c,
                  const farlands::Vec3& d, const float uv[4][2], const float colour[3],
                  int32_t layer, int32_t source);
    void add_triangle(const farlands::Vec3& a, const farlands::Vec3& b,
                      const farlands::Vec3& c, const float uv[3][2], const float colour[3],
                      int32_t layer, int32_t source);

    // Tests and writes depth against the world. Call after the terrain and before the marks.
    void draw(VkCommandBuffer cmd, const float view_projection[16], VkRenderPass pass);

    void sync_scene_pass(VkRenderPass pass, uint64_t generation);
    [[nodiscard]] int32_t skin_count() const { return static_cast<int32_t>(skins_.size()); }

private:
    struct Vertex {
        float x, y, z;
        float u, v;
        float r, g, b;
        float layer;
        float source;
    };

    bool build_pipeline(VkRenderPass pass);
    bool build_skin_image();
    bool ensure_capacity(VkDeviceSize bytes);

    Context* context_ = nullptr;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    detail::ScenePassStamp stamp_{};
    VkImageView block_view_ = VK_NULL_HANDLE;
    VkSampler block_sampler_ = VK_NULL_HANDLE;
    VkSampler skin_sampler_ = VK_NULL_HANDLE;
    VkImage skin_image_ = VK_NULL_HANDLE;
    VmaAllocation skin_allocation_ = VK_NULL_HANDLE;
    VkImageView skin_view_ = VK_NULL_HANDLE;
    VkBuffer buffer_ = VK_NULL_HANDLE;
    VmaAllocation allocation_ = VK_NULL_HANDLE;
    VkDeviceSize capacity_ = 0;
    const char* shader_dir_ = nullptr;
    std::vector<farlands::skin::Image> skins_;
    std::vector<Vertex> vertices_;
};

} // namespace vk1

#endif // FARLANDS_VK_SKIN_PASS_HPP
