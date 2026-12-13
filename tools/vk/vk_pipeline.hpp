#ifndef FARLANDS_VK_PIPELINE_HPP
#define FARLANDS_VK_PIPELINE_HPP

// -----------------------------------------------------------------------------
// V1's chunk pipeline and its texture array. Agent C's file.
//
// The pipeline is built for the engine's own chunk surface layout, not for a
// shape invented here: four streams at 24 bytes a vertex, `render::kChunkStream*`
// in render/render_device.hpp is the authority, and the shader decodes
//   position float32x3, light unorm8x4, material unorm8x4 (texture, ao, normal,
//   emissive), uv half2.
// A mismatch between that and the vertex input state is the first thing that
// renders wrong, so the two live next to each other on purpose.
// -----------------------------------------------------------------------------

#include "render/render_device.hpp"

#include "tools/vk/vk_allocator.hpp"
#include <vulkan/vulkan.h>

namespace vk1 {

// The chunk stream constants this pipeline is built from live in the engine's own
// seam; the alias keeps `render::kChunkStream*` readable here.
namespace render = VoxelEngine::render;

class Context;

// The graphics pipeline, its layout, and the shader modules it owns.
class ChunkPipeline {
public:
    // `shader_dir` is where `chunk.vert.spv` and `chunk.frag.spv` are read from
    // (SConstruct compiles them with the SDK's glslc; the scene driver passes the
    // directory in). `texture_layout` is the array's set layout, which this
    // pipeline's layout uses as set 0.
    // `environment_layout` is the frame environment's set layout (vk_environment.hpp),
    // bound as set 1: the fog and the sky light are per frame, not per surface, and a
    // 144-byte block does not fit the 80-byte push constant beside the matrix.
    bool create(Context& context, VkDescriptorSetLayout texture_layout,
                VkDescriptorSetLayout environment_layout, const char* shader_dir);
    void destroy();

    void bind(VkCommandBuffer cmd) const;
    VkPipeline pipeline() const { return pipeline_; }
    VkPipelineLayout layout() const { return layout_; }

private:
    Context* context_ = nullptr;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

// The texture arrays the shader samples, uploaded once: binding 0 is the block art (the
// checker from `render/texture_array_pixels.hpp` wherever a picture is missing) and
// binding 1 is the matching EMISSIVE array, black where a block does not glow. Two
// bindings and one sampler, which is the pair the game's terrain shader declares.
class TextureArray {
public:
    bool create(Context& context);
    void destroy();
    // Uploads the layers again from whatever texture source is active now, keeping the
    // layout, the set and the sampler: `/texturepack` calls it between frames, so the pack
    // a player picks is the picture on the next frame rather than on the next run.
    bool reload(Context& context);

    VkDescriptorSetLayout descriptor_set_layout() const { return set_layout_; }
    VkDescriptorSet descriptor_set() const { return set_; }
    // The array and its sampler, for a pass that makes its own set (the viewmodel).
    VkImageView view() const { return view_; }
    VkSampler sampler() const { return sampler_; }
    // The array itself, for a caller that writes one layer: the liquid strip's next frame is a
    // 16x16 copy into a single subresource (`vk_liquid_frames.cpp`), not a rebuild.
    VkImage image() const { return image_; }

private:
    Context* context_ = nullptr;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkImage image_ = VK_NULL_HANDLE;
    VmaAllocation allocation_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    VkImage emissive_image_ = VK_NULL_HANDLE;
    VmaAllocation emissive_allocation_ = VK_NULL_HANDLE;
    VkImageView emissive_view_ = VK_NULL_HANDLE;

    // The two arrays' pixels and images, from the active source. `create` and `reload`
    // are the same upload; only what surrounds it differs.
    bool build_layer_images(Context& context);
    void destroy_layer_images();
};

} // namespace vk1

#endif // FARLANDS_VK_PIPELINE_HPP
