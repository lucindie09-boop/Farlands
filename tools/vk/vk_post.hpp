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
// downsamples and two upsamples are added in front of it, as the game's BlurChain does.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "tools/vk/vk_allocator.hpp"
// The menu's panel blur, declared beside the chain it rebuilds: `vk_scene.cpp` calls it and
// does not have to grow a second include line for the one call.
#include "tools/vk/vk_panel_blur.hpp"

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

// The passes the game declares `filter_nearest` on their screen texture: `anime.gdshader`
// and `grain.gdshader`. Every other pass in the registry is linear, so this is the whole
// list, and it lives beside the sampler it chooses (vk_post_setup.cpp).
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
        // The direction itself, for the one line that says where the source was.
        float sun_direction[3] = {0.0f, 1.0f, 0.0f};
    };

    // `shader_dir` holds every pass's SPIR-V, compiled from tools/vk/shaders. False with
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

    // Draws every pass into the ping-pong targets, after `Context::end_scene_pass` and
    // before `Context::begin_present_pass`. Returns the image holding the final picture:
    // the scene target itself when no pass is on.
    [[nodiscard]] VkImageView run(VkCommandBuffer cmd, const Frame& frame);

    // The last picture, drawn over the whole swapchain image inside the present pass.
    void composite(VkCommandBuffer cmd, VkExtent2D extent, VkImageView source);

    [[nodiscard]] const std::vector<std::string>& pass_ids() const { return pass_ids_; }
    [[nodiscard]] bool active() const { return !passes_.empty(); }

private:
    // One recorded pass: its pipeline's name, its numbers, and whether it reads the frame
    // before this one (the phosphor trail).
    struct Pass {
        std::string shader;
        PostParams params;
        bool history = false;
    };

    bool create_targets();
    void destroy_targets();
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

    // One params buffer and one descriptor set per pass: a pass is recorded now and read
    // by the GPU later, so two passes cannot share one block.
    static constexpr int32_t kMaxPasses = 12;
    VkBuffer params_buffer_[kMaxPasses] = {};
    VmaAllocation params_allocation_[kMaxPasses] = {};
    void* params_mapped_[kMaxPasses] = {};
    VkDescriptorSet pass_set_[kMaxPasses] = {};
    VkDescriptorSet composite_set_ = VK_NULL_HANDLE;

    struct Pipeline {
        std::string shader;
        VkPipeline pipeline = VK_NULL_HANDLE;
    };
    std::vector<Pipeline> pipelines_;
    uint32_t frame_index_ = 0;
    bool godrays_reported_ = false;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_POST_HPP
