#ifndef FARLANDS_VK_LOD_PIPELINE_HPP
#define FARLANDS_VK_LOD_PIPELINE_HPP

// -----------------------------------------------------------------------------
// V1's far-field pipeline: the second graphics pipeline beside the chunk one.
//
// V1 could draw chunks as soon as the seam (src/render/render_device.hpp) had a
// Vulkan backend, because the chunk mesher's four streams ARE the seam's chunk
// layout. The far field is the same shape one level out: `src/lod` samples the world
// seed beyond the loaded world and merges its tiles per spacing level, and the
// surface it hands the device is the seam's LOD layout -- 44 bytes a vertex in four
// streams, triangle soup with no index buffer. That geometry needs its own vertex
// input state and its own shader, and that is all this file is.
//
// What it is NOT: it does not sample terrain, own tiles, decide the reach, or know
// what a chunk is. `src/lod` decides every one of those. This binds the one pipeline
// its merged levels are drawn with, and the device picks it per surface by material.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_scene_pass.hpp"
#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>

namespace vk1 {

class Context;

// What one far-field draw needs beyond the vertex data: the values the engine's
// material took as shader parameters, now passed down with the draw.
//
// The clip is the loaded world's own drawn radius. The far field owns only the ring
// BEYOND it, but the tiles straddling the edge are kept whole -- a tile spanning the
// edge is built once and stays correct while the player walks across it -- so the
// fragment stage discards what is inside the disc, rather than the tile set having a
// hole in it. A radius of zero disables the clip entirely.
//
// The fog range is the mode's own: the world's fog is tuned to the loaded radius and
// would erase everything this mode exists to draw, so the far field fades from the
// world's edge out to its own outer ring.
struct LodDrawParams {
    float clip_center_x = 0.0f;
    float clip_center_z = 0.0f;
    float clip_radius_blocks = 0.0f;
    // The texture-array layer a liquid quad wears, pushed by the grid because it is an
    // index into an array built from the loaded texture pack: a number written into the
    // shader would be right for one pack and wrong for the next.
    float water_layer = 0.0f;
    float fog_end_blocks = 4096.0f;
    float fog_begin_blocks = 512.0f;
};

// The push constant both stages share, laid out once here so the shader and the
// device cannot disagree about it:
//   offset  0  mat4   model-view-projection, column-major (the chunk pipeline's own)
//   offset 64  vec2   clip centre, world XZ
//   offset 72  float  clip radius in blocks, 0 = no clip
//   offset 76  float  the texture-array layer a liquid quad wears
//   offset 80  float  fog end, in blocks
//   offset 84  float  fog begin, in blocks
//
// One range visible to BOTH stages, because the device pushes the matrix and the six
// floats in a single call. It is not larger for a reason worth writing down: Vulkan
// only guarantees 128 bytes of push constant, and everything else the engine's
// material took as a uniform -- the sky, the colour grade, the water tint -- is a
// constant in V1's shader, because V1 has no environment or grade to feed it from.
inline constexpr uint32_t kLodPushBytes = 88;

class LodPipeline {
public:
    // `shader_dir` is where `lod.vert.spv` and `lod.frag.spv` are read from (SConstruct
    // compiles them with the SDK's glslc beside the chunk pair). `texture_layout` is the
    // array's set layout, used as set 0, exactly as ChunkPipeline does it.
    bool create(Context& context, VkDescriptorSetLayout texture_layout, const char* shader_dir);
    void destroy();

    // The far field draws into the same scene pass as the terrain, so it carries the same
    // stamp and rebuilds with it (see ChunkPipeline::sync_scene_pass).
    void sync_scene_pass(VkRenderPass pass, uint64_t generation);

    void bind(VkCommandBuffer cmd) const;
    VkPipeline pipeline() const { return pipeline_; }
    VkPipelineLayout layout() const { return layout_; }

private:
    bool build_pipeline(VkRenderPass pass);

    Context* context_ = nullptr;
    VkDescriptorSetLayout texture_layout_ = VK_NULL_HANDLE;
    std::string shader_dir_;
    detail::ScenePassStamp stamp_{};
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

} // namespace vk1

#endif // FARLANDS_VK_LOD_PIPELINE_HPP
