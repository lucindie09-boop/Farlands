#ifndef FARLANDS_VK_POST_HPP
#define FARLANDS_VK_POST_HPP

// -----------------------------------------------------------------------------
// The post-effect chain: the frame the world drew, read by one shader after another.
//
// The game walks `data/shaders.json` and gives every enabled pass a `ColorRect` with its
// own `BackBufferCopy`, so each pass samples the frame as drawn up to where it sits. V1
// has no tree of rects, so the same walk is a list of full-screen passes over two
// offscreen images: pass 0 reads the scene target and writes A, pass 1 reads A and writes
// B, and so on. One pass reading the frame and one writing it cannot share an image, which
// is why there are two.
//
// Every pass shares one descriptor layout -- the picture it reads, a params block, and (for
// the passes that ask) the frame before this one -- and one full-screen vertex shader. The
// difference between two passes is the fragment shader and the numbers, which is exactly
// what the registry describes.
//
// `blur` is the registry's entry and the last of six passes: the BlurChain's three
// downsamples and two upsamples are added in front of it, as `BlurChain` does.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context.hpp"
// The menu's panel blur, declared beside the chain it rebuilds: `vk_scene.cpp` calls it and
// does not have to grow a second include line for the one call.
#include "src/client/ui/vk_panel_blur.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
#include <vulkan/vulkan.h>

namespace vk1 {

class Context;

namespace detail {

// The shaders' own params block, declared again in shaders/post.glslinc. `screen` is
// (width, height, 1/width, 1/height) in pixels and `time` is (seconds, frame, strength, 0).
// The eight `p` rows are each shader's own; its file says which row is which param.
struct PostParams {
    float screen[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float time[4] = {0.0f, 0.0f, 1.0f, 0.0f};
    float p[8][4] = {};
};

// The anime ink's depth threshold: a silhouette is a place where a neighbour is further away by
// this share of the nearer surface's distance. A share, not a number of blocks, so a far wall
// inks like a near one and a slow slope inks neither. `anime.frag` reads it from p[2].z.
inline constexpr float kAnimeDepthEdge = 0.08f;

// The passes that sample their screen texture with nearest filtering: `anime` and
// `grain`. Every other pass in the registry is linear, so this is the whole list,
// and it lives beside the sampler it chooses (vk_post_setup.cpp).
[[nodiscard]] bool post_pass_nearest(const std::string& shader);

class PostChain {
public:
    struct Frame {
        VkExtent2D extent{};
        float seconds = 0.0f;
        // The god rays' source, from the sun projected to screen space: uv and how much of
        // it shows (0 behind the camera or at a horizon fade). The driver computes both.
        float sun_uv[2] = {0.5f, 0.5f};
        float sun_visibility = 0.0f;
        // The screen-space smear's own gate on top of `sun_visibility`: the sun's facing,
        // height ramp and on-screen fades, because that pass marches toward `sun_uv` and a
        // source it cannot see would smear from the frame's edge.
        float sun_smear_visibility = 0.0f;
        // The direction itself, for the one line that says where the source was.
        float sun_direction[3] = {0.0f, 1.0f, 0.0f};
        // The projection the scene pass drew with, for a pass that reads the depth: the anime
        // turns a depth sample into a distance with it, and the god rays unproject it to a
        // world point. The defaults are the camera's own (`src/client/render/vk_camera.cpp`:
        // near 0.1; `Camera::far_plane`: 4000 blocks), so a caller that does not set them
        // still gets an ink line that matches the frame.
        float near_plane = 0.1f;
        float far_plane = 4000.0f;
        // The same projection as 16 floats for the god rays' world-space march, and the
        // camera position the rays start from. Both are the frame's own values; a caller
        // that leaves them zero gets a march that cannot unproject and contributes nothing.
        float view_projection[16] = {};
        float camera_position[3] = {};
        // The three rows of the world-to-sun-clip matrix the shadow map was drawn with.
        float light_rows[12] = {};
    };

    // `shader_dir` holds every pass's SPIR-V, compiled from src/client/render/shaders. False with
    // `why` set when the composite cannot be built, which is fatal: the scene target is not
    // presentable, so nothing reaches the window without it.
    bool create(Context& context, const char* shader_dir, std::string& why);
    void destroy();
    // Rebuilds the targets after the window changed size. The chain's images are the
    // swapchain's size, and a pass recorded against the old ones would be the wrong frame.
    void ensure_size(VkExtent2D extent);

    // The effects a run asked for, in the registry's file order. `blur` becomes its six
    // passes. An id the registry does not hold is reported and skipped; it is a command
    // line's word, not a crash. The method prints one line: the passes it will draw.
    void set_effects(const std::vector<std::string>& ids);

    // The Sky page's two rows. The god rays are `GodRaysOverlay`, a node of its own
    // rather than a `data/shaders.json` entry, so the pass is added and removed here instead of
    // coming from a list. `quality` is the row's percent (25..200), the same number
    // `ray_samples` takes; it buys taps, not brightness.
    void set_godrays(bool on);
    void set_godrays_quality(int percent);
    // Which god-ray shader the pass runs: 0 is the sun shadow-map march (`godrays`),
    // 1 is the older screen-space smear toward the sun's projected position
    // (`godrays_blur`), which needs no shadow map and no depth and so also runs
    // with MSAA on.
    void set_godrays_style(int style);
    // The Sky page's Sun Haze row: a pass of its own, with no shadow map.
    void set_sun_haze(bool on);
    // The sun's shadow map, set each frame before `run`; null skips the god rays.
    void set_shadow_map(VkImageView view) { shadow_view_ = view; }

    // Screen Blur's two numbers, in the registry's own keys: `blur_amount` is the reach (0 leaves
    // the frame untouched, 1 is two and a half times the reference offset) and `blur_radius` the
    // reference offset in pixels. The chain carries them on every one of its six passes, as the
    // `BlurChain` pushes them to every material; a change patches the passes already built
    // rather than rebuilding the list, so a screen that borrows the pass costs no pass list.
    void set_blur(float amount, float radius);
    [[nodiscard]] float blur_amount() const { return blur_amount_; }
    [[nodiscard]] float blur_radius() const { return blur_radius_; }

    // One Shaders page switch: the effect joins or leaves the run's list, and the chain rebuilds,
    // so the picture changes on the next frame. The list is in the registry's own order after a
    // rebuild, whatever order the switches were flipped in.
    void set_effect_on(const std::string& id, bool on);
    // One of an effect's own rows, by the registry's key: stored, and pushed to the passes that
    // are already built, so a slider moves the picture without rebuilding the list.
    void set_effect_param(const std::string& id, const std::string& key, double number);
    [[nodiscard]] const std::vector<std::string>& effect_ids() const { return base_ids_; }

    // Camera Jitter's two rows. That effect draws nothing -- the driver writes its offset into
    // the camera -- so its pair is carried here, beside the list naming it.
    void set_camera_jitter(float strength, float rate);
    [[nodiscard]] float camera_jitter_strength() const { return jitter_strength_; }
    [[nodiscard]] float camera_jitter_rate() const { return jitter_rate_; }

    // Draws every pass into the ping-pong targets, after `Context::end_scene_pass` and
    // before `Context::begin_present_pass`. Returns the image holding the final picture:
    // the scene target itself when no pass is on.
    [[nodiscard]] VkImageView run(VkCommandBuffer cmd, const Frame& frame);

    // The last picture, drawn over the whole swapchain image inside the present pass.
    void composite(VkCommandBuffer cmd, VkExtent2D extent, VkImageView source);

    [[nodiscard]] const std::vector<std::string>& pass_ids() const { return pass_ids_; }
    [[nodiscard]] bool active() const { return !passes_.empty(); }
    // Whether a pass by this shader id is in the chain this frame -- the caller's
    // cheap check before paying for the work only that pass reads.
    [[nodiscard]] bool has_pass(const std::string& shader) const {
        return std::find(pass_ids_.begin(), pass_ids_.end(), shader) != pass_ids_.end();
    }

private:
    // Builds `passes_` from `base_ids_` plus the god rays when they are on. `set_effects` stores
    // the list and calls this, so the two rows and the command line share one builder.
    void rebuild();
    // One recorded pass: its pipeline's name, its numbers, and whether it reads the frame
    // before this one (the phosphor trail).
    struct Pass {
        std::string shader;
        PostParams params;
        bool history = false;
    };

    bool create_targets();
    void destroy_targets();
    // One in-flight slot's params buffers. Every slot gets a set at `create`; on a resize
    // only the slot being recorded is rebuilt, because the other slot's submission may
    // still be reading its own and its sets are rewritten on its next `run` anyway.
    bool create_slot_params(uint32_t slot);
    void destroy_slot_params(uint32_t slot);
    bool create_pipelines(std::string& why);
    // The pipeline for one fragment shader, built on first use from `<name>.frag.spv` and
    // the full-screen vertex shader. The render pass matters: an effect writes a chain
    // target, while the composite writes the swapchain image in the present pass.
    VkPipeline pipeline_for(const std::string& shader, VkRenderPass pass);
    bool create_history();
    void write_history(VkCommandBuffer cmd, VkImageView source);
    VkExtent2D extent_{};
    // The numbers a pass starts with, from `data/shaders.json`'s defaults.
    static void default_params(const std::string& id, PostParams& params);

    Context* context_ = nullptr;
    std::string shader_dir_;
    std::vector<Pass> passes_;
    std::vector<std::string> pass_ids_;

    // Two samplers, one layout: the linear one the passes read by default, and the nearest one
    // `post_pass_nearest` names. The set a pass binds carries whichever it chose.
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkSampler sampler_nearest_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;

    // Two scene-sized targets, their pass and framebuffers. Both end in SHADER_READ_ONLY,
    // which is what lets the next pass read one and write the other.
    VkImage target_image_[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    VmaAllocation target_allocation_[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    VkImageView target_view_[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    VkFramebuffer target_framebuffer_[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    VkRenderPass target_pass_ = VK_NULL_HANDLE;

    // The previous-frame pair (the phosphor trail): read from one, written to the other,
    // then the indices swap. A 1x1 black image stands in for the passes that do not ask.
    VkImage history_image_[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    VmaAllocation history_allocation_[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    VkImageView history_view_[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    int32_t history_read_ = -1;  // -1 until the first frame has written one
    bool history_valid_[2] = {false, false};
    VkImage blank_image_ = VK_NULL_HANDLE;
    VmaAllocation blank_allocation_ = VK_NULL_HANDLE;
    VkImageView blank_view_ = VK_NULL_HANDLE;

    // One params buffer and one descriptor set per pass PER FRAME SLOT: a pass is recorded
    // now and read by the GPU later, and with two frames in flight the other slot's
    // submission may still be reading its copies, so every host write below is indexed by
    // `Context::frame_slot()`. Two passes cannot share one block either way.
    static constexpr int32_t kMaxPasses = 12;
    VkBuffer params_buffer_[Context::kFrameSlots][kMaxPasses] = {};
    VmaAllocation params_allocation_[Context::kFrameSlots][kMaxPasses] = {};
    void* params_mapped_[Context::kFrameSlots][kMaxPasses] = {};
    VkDescriptorSet pass_set_[Context::kFrameSlots][kMaxPasses] = {};
    VkDescriptorSet composite_set_[Context::kFrameSlots] = {};

    struct Pipeline {
        std::string shader;
        VkPipeline pipeline = VK_NULL_HANDLE;
    };
    std::vector<Pipeline> pipelines_;
    uint32_t frame_index_ = 0;
    bool godrays_reported_ = false;
    // One line a run about the anime's depth ink, so a run says whether the pass could read the
    // depth instead of a reader having to guess from the picture.
    bool anime_reported_ = false;
    // What `set_effects` was last asked for, and the two Sky rows' state on top of it.
    std::vector<std::string> base_ids_;
    bool effects_started_ = false;
    bool godrays_on_ = false;
    bool haze_on_ = false;
    int godrays_quality_ = 25;
    int godrays_style_ = 0;
    // The sun's shadow map the god-rays pass binds at 4; null until a frame sets
    // it, which is also what keeps the pass from recording.
    VkImageView shadow_view_ = VK_NULL_HANDLE;
    // Screen Blur's own pair: `data/shaders.json`'s `blur` defaults until a screen holds the
    // pass at its own numbers (0.6 and 1.4, the panel's pair).
    float blur_amount_ = 0.2f;
    float blur_radius_ = 1.8f;
    float jitter_strength_ = 0.02f;
    float jitter_rate_ = 24.0f;

    // The page's own numbers, in the order they were set. A pass rebuilt because the list
    // changed takes them again, so a slider does not go back to the file's default when the
    // effect is switched off and on.
    struct ParamOverride {
        std::string id;
        std::string key;
        float value = 0.0f;
    };
    std::vector<ParamOverride> overrides_;
    void apply_overrides(const std::string& id, PostParams& params) const;
};

// One of an effect's rows at the slot `default_params` puts it in -- the two are the shader's own
// `p[]` layout, and `src/client/render/shaders/post.glslinc` is the third copy. False for a key the shader
// does not read.
[[nodiscard]] bool post_param_slot(const std::string& id, const std::string& key, float value,
                                   PostParams& params);

// The anime pass's own numbers: the projection's two planes and the edge share go into p[2], and
// the first frame says once whether there was a depth image to read at all, so a run answers that
// question instead of a reader guessing from the picture. `anime.frag` owns the rule that reads it.
inline void set_anime_depth_params(bool is_anime, const PostChain::Frame& frame,
                                   bool depth_available, PostParams& params, bool& reported) {
    if (!is_anime) return;
    params.p[2][0] = frame.near_plane;
    params.p[2][1] = frame.far_plane;
    params.p[2][2] = kAnimeDepthEdge;
    params.p[2][3] = 0.0f;
    if (reported) return;
    reported = true;
    if (depth_available) {
        std::printf("[v1] anime: depth ink on, near %.2f far %.2f, edge %.3f\n",
                    static_cast<double>(frame.near_plane),
                    static_cast<double>(frame.far_plane),
                    static_cast<double>(kAnimeDepthEdge));
    } else {
        std::printf("[v1] anime: depth ink off, no depth image\n");
    }
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_POST_HPP
