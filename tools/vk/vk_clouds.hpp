#ifndef FARLANDS_VK_CLOUDS_HPP
#define FARLANDS_VK_CLOUDS_HPP

// -----------------------------------------------------------------------------
// The clouds, as one translucent quad at the game's cloud height.
//
// The mask is not V1's: it is `CloudLayerDetail::cloud_values`, `count_above`,
// `threshold_for_count` and `generate_mask` -- the same functions the game's
// `CloudLayer` runs on its generation thread -- linked in from
// `src/godot_bindings/cloud_layer_generation.cpp`. That file touches no engine
// object (its only godot-cpp use is `HashMapHasherDefault`, a header-only hash), so
// V1 gets the same 512x512 tile the game gets, from the same seed.
//
// What this replaces is the Godot half: the texture upload, the shader material and
// the mesh. The look is the game's shader with the piece that needs
// `CloudLayerDetail::build_cloud_mesh` left out: one flat sheet, no extruded walls.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "tools/vk/vk_allocator.hpp"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace vk1 {

class Context;

namespace detail {

struct FrameEnvironment;

// The fixed numbers the layer is drawn with, from cloud_layer_internal.hpp, kept here
// so the pass can be read without opening the game's header.
inline constexpr float kCloudHeight = 408.0f;
inline constexpr float kCloudSize = 6144.0f;
inline constexpr float kWindSpeed = 1.2f;
inline constexpr float kCloudOpacity = 0.82f;
inline constexpr int kCloudMaskSize = 512;

class CloudPass {
public:
    // Builds the mask and uploads it, then the pipeline. `shader_dir` holds
    // clouds.vert.spv and clouds.frag.spv.
    bool create(Context& context, const char* shader_dir);
    void destroy();

    // One frame: the matrix, the eye the tile grid snaps to, and the wind's clock.
    void draw(VkCommandBuffer cmd, const float view_projection[16], float eye_x, float eye_z,
              float seconds);
    // The sun's elevation, which is the day/night blend the colour comes from.
    void update_environment(const FrameEnvironment& environment);

    [[nodiscard]] int32_t covered_texels() const { return covered_texels_; }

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
    Context* context_ = nullptr;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    VkImage image_ = VK_NULL_HANDLE;
    VmaAllocation allocation_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    // The colour blend and the set the pass was last drawn with.
    float sun_elevation_ = 1.0f;
    int32_t covered_texels_ = 0;
    farlands::Color day_color_{1.0f, 1.0f, 1.0f, 1.0f};
    farlands::Color night_color_{0.0f, 0.0f, 0.0f, 1.0f};
    int32_t cloud_layers_ = 3;
    float cloud_layer_spacing_ = 256.0f;
    std::vector<uint8_t> mask_pixels_;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_CLOUDS_HPP
