#ifndef FARLANDS_VK_SKIN_PASS_HPP
#define FARLANDS_VK_SKIN_PASS_HPP

// Textured bodies: the player's boxes, the goblins' triangles and what they hold.
//
// One descriptor set a frame slot, two pipelines over it. The streamed one takes world-space
// triangles in a vertex buffer rebuilt every frame (the player, the chips, the held things,
// the drops). The
// instanced one takes a model's rest mesh uploaded once and a body's part matrices in a storage
// buffer, so a crowd of bodies is one draw a model and a pose a body (`vk_skin_pass_instanced.cpp`).
//
// The set has three bindings: the skin atlas (one layer per body's PNG, nearest sampled), the
// world's block array, and the instanced path's per-body poses. A vertex says which array it
// reads with `source`: 0 skin, 1 block, 2 a plain colour (the palette a face falls back to).
//
// The pipeline writes depth and culls nothing, so a box's far faces are hidden by its near
// ones instead of painting over them. That is the fix for the old flat overlay path.

#include "core/base_types.hpp"
#include "core/skin_manager.hpp"
#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/mobs/vk_mob_mesh.hpp"
#include "src/client/render/vk_scene_pass.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <utility>
#include <vector>

namespace VoxelEngine {
class ChunkMap;
}

namespace vk1 {
class Context;
class TextureArray;

class SkinPass {
public:
    // `blocks` is the world's array, already built; `env_layout` is the frame environment's
    // set layout, bound as set 1 so a body takes the world's own light instead of the
    // flat colour it was given. The array is
    // kept, not its view: a `/texturepack` or compression reload replaces the image behind
    // the same set layout, and a captured VkImageView would sample freed memory until the
    // next `begin` re-reads it.
    bool create(Context& context, const TextureArray& blocks, const char* shader_dir,
                VkDescriptorSetLayout env_layout);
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
                  int32_t layer, int32_t source, const float* light_override = nullptr);
    void add_triangle(const farlands::Vec3& a, const farlands::Vec3& b,
                      const farlands::Vec3& c, const float uv[3][2], const float colour[3],
                      int32_t layer, int32_t source, const float* light_override = nullptr);
    // A rest-pose mob mesh, uploaded once per model (the mesh is static; a frame sends the pose).
    // Returns the mesh's id, or -1 when the instanced pipeline never built. The vertex list is
    // `detail::MobVertex`, three a triangle, and stays valid for the run.
    int32_t register_mob_mesh(const std::vector<detail::MobVertex>& vertices);
    // One body's pose for the frame: `rows` is three rows a part (r0.xyz, tx, r1.xyz, ty,
    // r2.xyz, tz), `part_count` how many the body has and `layer` its skin's atlas layer. The
    // body's own cell light is `light` (rgb block, a sky), one cell per body. `flash` is the
    // hit's 0..1 red (`mob_hurt::flash_amount`), one value a body.
    void add_mob_instance(int32_t mesh, const float* rows, int32_t part_count,
                          const float light[4], int32_t layer, float flash);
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
        // The cell's light (`item_light`): rgb the block channels and a the sky
        // channel, each through `kBlockBrightness`. A negative `a` marks an unlit quad.
        float lr, lg, lb, la;
    };

    // One body's part matrices and its cell light, as `skin_instanced.vert` reads them from the
    // storage buffer. The part rows are `mob_pose::write_rows`' three rows of four floats; the
    // shader indexes the fixed `kMobMaxParts` array, and the padding keeps the stride 16-aligned.
    struct MobInstance {
        float parts[detail::kMobMaxParts][12];
        float light[4];
        float layer;
        // The hit flash's 0..1, read by the shader as the vec4's y with `layer` as its x.
        float flash;
        float pad[2];
    };
    static_assert(sizeof(MobInstance) == detail::kMobMaxParts * 48 + 32,
                  "MobInstance must match skin_instanced.vert's std430 struct");
    struct MobMesh {
        VkBuffer buffer = VK_NULL_HANDLE;
        VmaAllocation allocation = VK_NULL_HANDLE;
        uint32_t vertices = 0;
    };

    bool build_pipeline(VkRenderPass pass);
    // The instanced pipeline and its buffer, split to `vk_skin_pass_instanced.cpp` at the line cap.
    bool build_instanced_pipeline(VkRenderPass pass);
    bool ensure_instance_capacity(uint32_t slot, VkDeviceSize bytes);
    void draw_instances(VkCommandBuffer cmd);
    void destroy_instanced();
    bool build_skin_image();
    bool ensure_capacity(uint32_t slot, VkDeviceSize bytes);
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
    // One descriptor set a frame slot: with two frames in flight the set a frame binds must be
    // its own, because the other slot's frame may still be reading its own while this one is
    // recorded. `begin()` repairs bindings 0 and 1 on the slot it runs for.
    VkDescriptorSet set_[Context::kFrameSlots] = {};
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    // The same fragment stage over the rest-pose mesh, with the body's part matrices in the
    // storage buffer: one draw a model for a whole crowd.
    VkPipeline instanced_pipeline_ = VK_NULL_HANDLE;
    detail::ScenePassStamp stamp_{};
    const TextureArray* blocks_ = nullptr;
    VkSampler skin_sampler_ = VK_NULL_HANDLE;
    VkImage skin_image_ = VK_NULL_HANDLE;
    VmaAllocation skin_allocation_ = VK_NULL_HANDLE;
    VkImageView skin_view_ = VK_NULL_HANDLE;
    // A rebuilt skin array's previous image, kept per slot until that slot's next `begin()`:
    // the fence wait there proves the frame that last bound the old view has finished, so the
    // other slot's in-flight frame is never sampling freed memory.
    struct RetiredSkin {
        VkImage image;
        VmaAllocation allocation;
        VkImageView view;
    };
    std::vector<RetiredSkin> retired_skins_[Context::kFrameSlots];
    // What each slot's set currently names for bindings 0 and 1, so `begin()` rewrites a set
    // only when the shared textures actually changed -- and only the slot being recorded.
    VkImageView bound_skin_view_[Context::kFrameSlots] = {};
    VkImageView bound_block_view_[Context::kFrameSlots] = {};
    VkSampler bound_block_sampler_[Context::kFrameSlots] = {};
    // The streamed vertex buffer, one a frame slot: the frame writes straight into its own
    // (`VMA_ALLOCATION_CREATE_MAPPED_BIT`) and flushes only the range it wrote, instead of
    // mapping, flushing the whole buffer and unmapping every frame.
    VkBuffer buffer_[Context::kFrameSlots] = {};
    VmaAllocation allocation_[Context::kFrameSlots] = {};
    VkDeviceSize capacity_[Context::kFrameSlots] = {};
    void* mapped_[Context::kFrameSlots] = {};
    // The instanced path's own buffers, one pose stream a frame slot and one static mesh a
    // model.
    VkBuffer instance_buffer_[Context::kFrameSlots] = {};
    VmaAllocation instance_allocation_[Context::kFrameSlots] = {};
    VkDeviceSize instance_capacity_[Context::kFrameSlots] = {};
    void* instance_mapped_[Context::kFrameSlots] = {};
    // Instance buffers replaced by a growing crowd, kept until the pass is torn down: the frame
    // that still has one bound may not have finished, so they cannot be freed when they are
    // dropped (`ensure_instance_capacity`).
    std::vector<std::pair<VkBuffer, VmaAllocation>> retired_instances_;
    std::vector<MobMesh> mob_meshes_;
    std::vector<std::vector<MobInstance>> instances_;
    const char* shader_dir_ = nullptr;
    const VoxelEngine::ChunkMap* light_map_ = nullptr;
    int32_t light_cell_[3] = {0x7FFFFFFF, 0x7FFFFFFF, 0x7FFFFFFF};
    uint16_t light_word_ = 0;
    std::vector<farlands::skin::Image> skins_;
    std::vector<Vertex> vertices_;
};

} // namespace vk1

#endif // FARLANDS_VK_SKIN_PASS_HPP
