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

namespace VoxelEngine {
class ChunkMap;
}

namespace vk1 {
class Context;

class SkinPass {
public:
    // `block_view` and `block_sampler` are the world's array, already built; `env_layout`
    // is the frame environment's set layout, bound as set 1 so a body takes the world's
    // own light (`item_lighting.gdshaderinc`) instead of the flat colour it was given.
    bool create(Context& context, VkImageView block_view, VkSampler block_sampler,
                const char* shader_dir, VkDescriptorSetLayout env_layout);
    void destroy();

    // A skin image added to the array. Layers are stable once given out; a new image rebuilds
    // the array image. The player registers once and each mob model once, so this is a startup
    // cost and not a per-frame one.
    int32_t register_skin(const farlands::skin::Image& image);

    // One frame's geometry. `clear` starts it empty. `set_light_map` names the world the
    // cell light is read from, once a frame before the first `add_*`; without one every
    // primitive is lit by open sky.
    void begin();
    void set_light_map(const VoxelEngine::ChunkMap* map);
    void add_quad(const farlands::Vec3& a, const farlands::Vec3& b, const farlands::Vec3& c,
                  const farlands::Vec3& d, const float uv[4][2], const float colour[3],
                  int32_t layer, int32_t source);
    void add_triangle(const farlands::Vec3& a, const farlands::Vec3& b,
                      const farlands::Vec3& c, const float uv[3][2], const float colour[3],
                      int32_t layer, int32_t source);
    // A quad that keeps its colour as authored: the drop shadow is a dark decal, not a
    // surface the world's light should reach.
    void add_quad_unlit(const farlands::Vec3& a, const farlands::Vec3& b,
                        const farlands::Vec3& c, const farlands::Vec3& d, const float uv[4][2],
                        const float colour[3], int32_t layer, int32_t source);

    // Tests and writes depth against the world. Call after the terrain and before the marks.
    // `env_set` is the frame environment's descriptor set, bound as set 1.
    void draw(VkCommandBuffer cmd, const float view_projection[16], VkRenderPass pass,
              VkDescriptorSet env_set);

    void sync_scene_pass(VkRenderPass pass, uint64_t generation);
    [[nodiscard]] int32_t skin_count() const { return static_cast<int32_t>(skins_.size()); }

private:
    struct Vertex {
        float x, y, z;
        float u, v;
        float r, g, b;
        float layer;
        float source;
        // The cell's light, the game's `item_light`: rgb the block channels and a the sky
        // channel, each through `kBlockBrightness`. A negative `a` marks an unlit quad.
        float lr, lg, lb, la;
    };

    bool build_pipeline(VkRenderPass pass);
    bool build_skin_image();
    bool ensure_capacity(VkDeviceSize bytes);
    // The `item_light` word of the cell a world position is in: the mesher's own brightness
    // curve over the packed word, so a body and the ground it stands on agree at any hour.
    // One cell is remembered: a body's triangles are added cell by cell, so the lookup is
    // paid once a cell and not once a triangle.
    void light_at(const farlands::Vec3& at, float out[4]);
    void push_vertex(const farlands::Vec3& p, float u, float v, const float colour[3],
                     int32_t layer, int32_t source, const float light[4]);

    Context* context_ = nullptr;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout env_layout_ = VK_NULL_HANDLE;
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
    const VoxelEngine::ChunkMap* light_map_ = nullptr;
    int32_t light_cell_[3] = {0x7FFFFFFF, 0x7FFFFFFF, 0x7FFFFFFF};
    uint16_t light_word_ = 0;
    std::vector<farlands::skin::Image> skins_;
    std::vector<Vertex> vertices_;
};

} // namespace vk1

#endif // FARLANDS_VK_SKIN_PASS_HPP
