#ifndef FARLANDS_VK_CLOUDS_HPP
#define FARLANDS_VK_CLOUDS_HPP

// -----------------------------------------------------------------------------
// The clouds: the coverage mask extruded into its own volume, as one indexed draw per
// layer.
//
// The mask is `CloudLayerDetail::cloud_values`, `count_above`,
// `threshold_for_count` and `generate_mask` -- run once per layer with fixed
// seeds and coverage-scaled thresholds -- from
// `src/render/cloud_layer_generation.cpp`, which includes no
// engine header, so the client gets the same 512x512 tiles.
//
// The geometry is `render/cloud_mesh`'s build -- the greedy top and
// bottom and the four walls of every covered edge -- with the shell's rim shaded
// darker. One flat sheet was the old shape; the mask now lives in the
// vertices, so no texture is sampled.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "render/cloud_layer_generation.hpp"
#include "render/cloud_mesh.hpp"
#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_scene_pass.hpp"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {

class Context;

namespace detail {

struct FrameEnvironment;

// The fixed numbers the layer is drawn with, from cloud_layer_internal.hpp, kept here
// so the pass can be read without opening that header.
inline constexpr float kCloudHeight = 408.0f;
inline constexpr float kCloudSize = 6144.0f;
inline constexpr float kWindSpeed = 1.2f;
inline constexpr float kCloudOpacity = 0.82f;
inline constexpr int kCloudMaskSize = 512;
// The mask's texel size in blocks and the volume's height, also from cloud_layer_internal.hpp.
inline constexpr float kCloudCellSize = 12.0f;
inline constexpr float kCloudThickness = 4.0f;

class CloudPass {
public:
    // Builds the mask, its mesh and the buffers, then the pipeline. `shader_dir` holds
    // clouds.vert.spv and clouds.frag.spv.
    bool create(Context& context, const char* shader_dir);
    void destroy();

    // Follows the scene pass, as every pipeline built against it does: the sheet that writes no
    // depth still has to be drawn with a pipeline the pass accepts.
    void sync_scene_pass(VkRenderPass pass, uint64_t generation);

    // One frame: the matrix, the eye the shell's inside faces are tested against and the
    // tile grid snaps to, and the wind's clock.
    void draw(VkCommandBuffer cmd, const float view_projection[16], float eye_x, float eye_y,
              float eye_z, float seconds);
    // The sun's elevation, which is the day/night blend the colour comes from.
    void update_environment(const FrameEnvironment& environment);

    [[nodiscard]] int32_t covered_texels() const { return covered_texels_; }
    [[nodiscard]] int32_t wall_quads() const { return wall_quads_; }

    // Lighting page cloud controls: day/night tint, layer count (0..3), and vertical spacing.
    void set_day_cloud_color(const farlands::Color& c) { day_color_ = c; }
    void set_night_cloud_color(const farlands::Color& c) { night_color_ = c; }
    void set_cloud_layers(int32_t layers) { cloud_layers_ = std::clamp(layers, 0, 3); }
    void set_cloud_layer_spacing(float spacing) {
        cloud_layer_spacing_ = std::clamp(spacing, 16.0f, 512.0f);
    }
    [[nodiscard]] int32_t cloud_layers() const { return cloud_layers_; }
    [[nodiscard]] float cloud_layer_spacing() const { return cloud_layer_spacing_; }

private:
    // One layer's geometry: the game generates a mask and a mesh per layer --
    // different seeds, coverage-scaled thresholds -- so each needs its own pair.
    struct LayerBuffers {
        VkBuffer vertex_buffer = VK_NULL_HANDLE;
        VmaAllocation vertex_allocation = VK_NULL_HANDLE;
        VkBuffer index_buffer = VK_NULL_HANDLE;
        VmaAllocation index_allocation = VK_NULL_HANDLE;
        uint32_t index_count = 0;
        int32_t covered = 0;
        int32_t walls = 0;
    };
    bool upload_mesh(const farlands::render::clouds::Mesh& mesh, LayerBuffers& layer);
    // The pipeline object alone, against `pass` (see ChunkPipeline::build_pipeline).
    bool build_pipeline(VkRenderPass pass);

    Context* context_ = nullptr;
    std::string shader_dir_;
    detail::ScenePassStamp stamp_{};
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    // Depth only: each layer lays down its nearest faces with this before pipeline_ colours
    // them, so a cloud's far faces never blend through its near ones.
    VkPipeline depth_pipeline_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    // The masks' geometry: one host-visible vertex buffer and one index buffer per
    // layer, built once. The volumes are never edited, so they do not need
    // device-local copies.
    LayerBuffers layers_[CloudLayerDetail::kLayerCount];
    // Diagnostics for the startup log: the covered texels and walls across layers.
    int32_t covered_texels_ = 0;
    int32_t wall_quads_ = 0;
    // The per-frame wind: wind_offset_ = fmod(wind_offset_ + speed*delta, tile),
    // accumulated from the first drawn frame so its phase matches the node's.
    double wind_offset_ = 0.0;
    double last_seconds_ = -1.0;
    // The colour blend the pass was last drawn with.
    float sun_elevation_ = 1.0f;
    // The sky's horizon colour, which the fragment shader's distance fade blends
    // the deck into; the defaults match FrameEnvironment's.
    float horizon_color_[3] = {0.7f, 0.8f, 0.95f};
    farlands::Color day_color_{1.0f, 1.0f, 1.0f, 1.0f};
    farlands::Color night_color_{0.0f, 0.0f, 0.0f, 1.0f};
    int32_t cloud_layers_ = 3;
    float cloud_layer_spacing_ = 256.0f;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_CLOUDS_HPP
