#ifndef FARLANDS_VK_PIPELINE_HPP
#define FARLANDS_VK_PIPELINE_HPP

// -----------------------------------------------------------------------------
// V1's chunk pipeline and its texture array. Agent C's file.
//
// The pipeline is built for the engine's own chunk surface layout, not for a
// shape invented here: four streams at 24 bytes a vertex, `render::kChunkStream*`
// in render/render_device.hpp is the authority, and the pull vertex shader
// decodes   position float32x3, light unorm8x4, material unorm8x4 (texture, ao,
// normal, emissive), uv half2 -- fetched through the device addresses in the
// per-draw parameter block rather than through vertex bindings.
// A mismatch between that and the fetch is the first thing that
// renders wrong, so the two live next to each other on purpose.
// -----------------------------------------------------------------------------

#include "render/render_device.hpp"

#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_scene_pass.hpp"
#include "src/client/render/vk_texture_mips.hpp"
#include <vulkan/vulkan.h>

#include <cstdint>

#include <string>

namespace vk1 {

// The chunk stream constants this pipeline is built from live in the engine's own
// seam; the alias keeps `render::kChunkStream*` readable here.
namespace render = VoxelEngine::render;

class Context;

// The graphics pipeline, its layout, and the shader modules it owns.
class ChunkPipeline {
public:
    // `shader_dir` is where `chunk.vert.spv` and `chunk.frag.spv` are read from
    // (CMake compiles them with the SDK's glslc; the scene driver passes the
    // directory in). `texture_layout` is the array's set layout, which this
    // pipeline's layout uses as set 0; `environment_layout` is set 1 (the frame
    // environment, view-projection included) and `params_layout` set 2 (the
    // per-draw parameter block the pull vertex shader reads, vk_indirect.hpp).
    // The draws are indirect, so there is no push constant and no vertex input
    // state: the shader fetches the surface's streams through device addresses.
    bool create(Context& context, VkDescriptorSetLayout texture_layout,
                VkDescriptorSetLayout environment_layout,
                VkDescriptorSetLayout params_layout, const char* shader_dir);
    void destroy();

    // Keeps the pipeline valid when the scene pass is rebuilt (an MSAA change; a resize does
    // not move the pass). Called once a frame by the frame's pass list, before the chunks are
    // drawn. A pipeline that was never built is left alone: there is nothing to be stale.
    void sync_scene_pass(VkRenderPass pass, uint64_t generation);

    void bind(VkCommandBuffer cmd) const;
    VkPipeline pipeline() const { return pipeline_; }
    VkPipelineLayout layout() const { return layout_; }

private:
    // The pipeline object alone, against `pass`. `create` calls it once and `sync_scene_pass`
    // calls it again when the pass moved; the layout, the sets and the buffers are all
    // pass-independent, so they are not rebuilt here.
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
    // The array itself, for a caller that writes one layer. NOTE: the liquid strip's next frame
    // must go through `write_layer` below rather than a 16x16 copy of its own -- a copy would
    // leave that layer's mip levels on the frame the array was built with, and would be the wrong
    // bytes entirely once the array is BC1 (`vk_liquid_frames.cpp` is the caller that has to
    // switch).
    VkImage image() const { return image_; }

    // The Render page's three block-texture rows, on the live array. The two filter rows recreate
    // the sampler and nothing else; Compression rebuilds the two images in the other format, which
    // goes through `reload` so the set layout and the pipelines built against it survive.
    // `mipmaps_enabled_` and `mipmap_bias_` are the table's defaults
    // (src/ui/settings_table_render.hpp: on, 0.1), and they are kept here the way the game's
    // TextureArrayGenerator keeps them, so a `/texturepack` reload takes the current rows.
    bool set_mip_filter(bool enabled, float bias);
    [[nodiscard]] float mip_levels() const;
    // The two values in force, so a row that moves ONE of them (the toggle, then the slider)
    // keeps the other: `vk_apply_render.cpp` passes the stored half back with the new one.
    [[nodiscard]] bool mipmaps_enabled() const { return mipmaps_enabled_; }
    [[nodiscard]] float mipmap_bias() const { return mipmap_bias_; }
    bool set_compressed(bool enabled);
    [[nodiscard]] bool compressed() const { return compressed_; }
    // One layer's new pixels at EVERY level of the chain, in the array's own format: the liquid
    // strip's next frame, so an animated layer still works when the array is compressed and its
    // mips do not show the frame the array was built with.
    bool write_layer(Context& context, int32_t layer, const uint8_t* rgba);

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
    // The baked-model array (data/block_models.json): 64 px layers, sampled by
    // the material byte's high bit instead of the texture byte's array.
    VkImage model_image_ = VK_NULL_HANDLE;
    VmaAllocation model_allocation_ = VK_NULL_HANDLE;
    VkImageView model_view_ = VK_NULL_HANDLE;
    uint32_t model_levels_ = 1;

    // The two arrays' pixels and images, from the active source. `create` and `reload`
    // are the same upload; only what surrounds it differs.
    bool build_layer_images(Context& context);
    void destroy_layer_images();

    // Recreates the sampler from the stored values -- the bias clamped to the device's own
    // `maxSamplerLodBias`, `maxLod` at the last level the image has -- and rewrites the two
    // bindings that name it. A sampler cannot be destroyed under a recorded frame, so it waits
    // for the device first; that is off the frame path either way.
    bool build_sampler(Context& context, bool announce);
    void update_descriptor_set();

    bool mipmaps_enabled_ = true;
    float mipmap_bias_ = 0.1f;
    bool compressed_ = false;
    // The chain the image actually has (BC1's is shorter), which is what the sampler's last level
    // and the row's own line are read from.
    uint32_t levels_ = 1;
    ArrayFormat format_{};
};

} // namespace vk1

#endif // FARLANDS_VK_PIPELINE_HPP
