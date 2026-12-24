#ifndef FARLANDS_VK_CONTEXT_TARGETS_HPP
#define FARLANDS_VK_CONTEXT_TARGETS_HPP

// -----------------------------------------------------------------------------
// The surface half of the Vulkan context: the swapchain and its images, views
// and per-image present semaphores; the depth image, the present render pass
// and the framebuffers; the scene target the world draws into (its colour,
// depth, MSAA attachments, pass and framebuffer, and the pass generation the
// scene pipelines watch); and the two host read-backs -- `--shot`'s capture
// buffer and the reticle's frame tile.
//
// Everything here is rebuilt when the window changes size, which is why it is
// one class: `resize` only marks the wish, `recreate` does the teardown and
// rebuild at `begin_frame` before anything is recorded. The class borrows the
// device through its owning `Context` (`owner_`), which is also where the
// frame fences and the presenter live that a rebuild must wait on.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context_internal.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {

class Context;
class Window;
struct FrameTile;

class ContextTargets {
public:
    explicit ContextTargets(Context* owner) : owner_(owner) {}

    // The create() sequence's surface steps, in order. `set_pending_size` first
    // names the window's size for a surface that reports no current extent.
    void set_pending_size(uint32_t width, uint32_t height) {
        pending_width_ = width;
        pending_height_ = height;
    }
    bool create_swapchain();
    bool create_depth_resources();
    bool create_render_pass();
    bool create_framebuffers();
    bool create_scene_resources();
    // Tears down and rebuilds everything above for the pending size. Waits the
    // frame fences and drains the presenter first, so no submission or present
    // still names what is about to die.
    bool recreate();
    // A new window size. A no-op when the extent is unchanged, so a driver that
    // calls it every frame is fine; a zero extent (minimized) keeps the old size.
    void resize(uint32_t width, uint32_t height);
    // Everything this class owns, bottom-up. Only safe once the device is idle.
    void destroy();

    // Rebuilds the scene target at `samples` (1, 2, 4 or 8), clamped to what the
    // device can do for colour AND depth together. Waits for the frame fences
    // first, so the settings row may call it mid-run; the rebuild bumps
    // `scene_pass_generation` and every scene pipeline follows on its next draw.
    bool set_sample_count(uint32_t samples);

    // The present mode to ASK for when the swapchain is (re)built. FIFO is the
    // default; `--novsync` asks for mailbox and falls back to immediate, then fifo.
    void prefer_present_mode(VkPresentModeKHR mode) { preferred_present_mode_ = mode; }
    // The mode actually created, which is not the preferred one when the surface
    // does not offer it.
    [[nodiscard]] VkPresentModeKHR present_mode() const { return present_mode_; }

    // Whether a rebuild is owed at the next `begin_frame`.
    [[nodiscard]] bool rebuild_wanted() const { return rebuild_wanted_; }
    void set_rebuild_wanted(bool wanted) { rebuild_wanted_ = wanted; }

    // `--shot`: while enabled, `end_frame` copies the swapchain image into a
    // host-visible buffer BEFORE presenting it. `captured_frame` returns the
    // tightly packed top-down bytes in the swapchain colour format and the
    // extent of the last completed frame, or null before one landed.
    void set_frame_capture(bool enabled) { capture_enabled_ = enabled; }
    [[nodiscard]] bool capture_enabled() const { return capture_enabled_; }
    [[nodiscard]] bool ensure_capture_buffer();
    [[nodiscard]] const uint8_t* captured_frame(VkExtent2D& extent);
    void note_capture_ready(bool ready) { capture_ready_ = ready; }
    // The --shot copy itself, recorded by `Context::end_frame` while the acquired
    // image is still ours: barriers, the buffer barrier that orders it against the
    // previous submit's write to the shared read-back, and the copy back to
    // PRESENT_SRC. False when capture is off or the buffer cannot be made.
    bool record_capture_copy(VkCommandBuffer cmd, uint32_t image_index);

    // The reticle's contrast source: a block of the frame around the screen's
    // centre, copied out of the scene image at the end of a frame and read two
    // frames later. `record` is recorded after `end_scene_pass`; `take` returns
    // false until one frame has been copied. Both take the frame's slot.
    void record_frame_tile(VkCommandBuffer cmd, uint32_t slot);
    [[nodiscard]] bool take_frame_tile(FrameTile& tile, uint32_t slot);

    // ---- what Context's frame recording and the public getters read ----
    [[nodiscard]] VkSwapchainKHR swapchain() const { return swapchain_; }
    [[nodiscard]] const std::vector<VkImage>& images() const { return images_; }
    [[nodiscard]] VkImage swapchain_image(uint32_t index) const {
        return index < images_.size() ? images_[index] : VK_NULL_HANDLE;
    }
    // `render_finished_[i]` belongs to `images_[i]`; it is created and destroyed
    // with the swapchain, so a rebuild resizes it with the image list.
    [[nodiscard]] VkSemaphore present_semaphore(uint32_t index) const {
        return index < render_finished_.size() ? render_finished_[index]
                                               : VK_NULL_HANDLE;
    }
    [[nodiscard]] VkRenderPass render_pass() const { return render_pass_; }
    [[nodiscard]] VkRenderPass scene_pass() const { return scene_pass_; }
    [[nodiscard]] VkFramebuffer scene_framebuffer() const { return scene_framebuffer_; }
    [[nodiscard]] uint32_t present_framebuffer_count() const {
        return static_cast<uint32_t>(framebuffers_.size());
    }
    [[nodiscard]] VkFramebuffer present_framebuffer(uint32_t index) const {
        return index < framebuffers_.size() ? framebuffers_[index] : VK_NULL_HANDLE;
    }
    [[nodiscard]] VkExtent2D extent() const { return extent_; }
    [[nodiscard]] VkFormat color_format() const { return color_format_; }
    // Changes every time the scene pass is DESTROYED AND REBUILT; see
    // `Context::scene_pass_generation` for why pipelines watch it.
    [[nodiscard]] uint64_t scene_pass_generation() const { return scene_pass_generation_; }
    [[nodiscard]] uint32_t sample_count() const { return sample_count_; }
    [[nodiscard]] VkSampleCountFlagBits sample_count_flag() const { return scene_samples_; }
    [[nodiscard]] VkImageView scene_color_view() const { return scene_view_; }
    [[nodiscard]] VkImage scene_color_image() const { return scene_image_; }
    [[nodiscard]] VkImageView scene_depth_view() const {
        return scene_depth_sampled_ ? scene_depth_view_ : VK_NULL_HANDLE;
    }
    [[nodiscard]] VkFormat scene_depth_format() const { return depth_format_; }
    [[nodiscard]] VkImageView hiz_depth_view() const {
        if (scene_samples_ == VK_SAMPLE_COUNT_1_BIT) {
            return scene_depth_sampled_ ? scene_depth_view_ : VK_NULL_HANDLE;
        }
        return scene_depth_can_sample_ ? scene_msaa_depth_view_ : VK_NULL_HANDLE;
    }
    [[nodiscard]] VkImage hiz_depth_image() const {
        return scene_samples_ == VK_SAMPLE_COUNT_1_BIT ? scene_depth_image_
                                                     : scene_msaa_depth_image_;
    }

private:
    // The teardown halves of the create/recreate pairs above, and the scene
    // target's own destroyers (pass + attachments), which `set_sample_count`
    // and `recreate` call without touching the swapchain's.
    void destroy_swapchain_views();
    void destroy_scene_attachments();
    void destroy_scene_resources();

    // The window size the driver last asked for, and whether the swapchain has
    // to be rebuilt to match it. Rebuilds happen at `begin_frame`, before
    // anything is recorded: a rebuild after an acquire would abandon a
    // signalled semaphore.
    uint32_t pending_width_ = 0;
    uint32_t pending_height_ = 0;
    bool rebuild_wanted_ = false;

    // The device, allocator and presenter a rebuild must wait on, and the frame
    // fences `wait_frame` covers. Never null after construction; the Context
    // outlives this.
    Context* owner_;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat color_format_ = VK_FORMAT_UNDEFINED;
    VkExtent2D extent_{0, 0};
    std::vector<VkImage> images_;
    std::vector<VkImageView> image_views_;
    // One a swapchain image, not one for the run: the present engine may still be waiting on the
    // semaphore of an image whose frame has already completed, and the frame fence proves nothing
    // about that. `render_finished_[i]` belongs to `images_[i]`; it is created and destroyed with
    // the swapchain, so a rebuild resizes it with the image list.
    std::vector<VkSemaphore> render_finished_;

    VkFormat depth_format_ = VK_FORMAT_UNDEFINED;
    VkImage depth_image_ = VK_NULL_HANDLE;
    // A VMA suballocation, not a device memory object of its own: the depth image
    // is rebuilt on every resize, and one allocation per resize is the same leak of
    // the device's 4096 that the surfaces had.
    VmaAllocation depth_allocation_ = VK_NULL_HANDLE;
    VkImageView depth_view_ = VK_NULL_HANDLE;

    VkRenderPass render_pass_ = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> framebuffers_;

    // The scene target's own colour and depth, its pass and its one framebuffer.
    // The depth here is separate from the swapchain pass's: the present pass draws
    // a quad and the HUD, which need no depth test, so only the scene pass takes one.
    VkImage scene_image_ = VK_NULL_HANDLE;
    VmaAllocation scene_allocation_ = VK_NULL_HANDLE;
    VkImageView scene_view_ = VK_NULL_HANDLE;
    VkImageView scene_render_view_ = VK_NULL_HANDLE;  // sRGB view of scene_image_: 3D draw / resolve
    VkImage scene_depth_image_ = VK_NULL_HANDLE;
    VmaAllocation scene_depth_allocation_ = VK_NULL_HANDLE;
    VkImageView scene_depth_view_ = VK_NULL_HANDLE;
    // Whether that depth image was created with SAMPLED usage: `create_scene_resources`
    // asks the format for the feature first, so `scene_depth_view()` answers null
    // rather than binding an image the device cannot sample.
    bool scene_depth_sampled_ = false;
    // The same feature answer before the sample-count gate: the multisampled
    // depth takes SAMPLED usage too, for Hi-Z's texelFetch resolve, so its
    // view is answerable even though `scene_depth_view()` stays null above
    // one sample.
    bool scene_depth_can_sample_ = false;
    VkRenderPass scene_pass_ = VK_NULL_HANDLE;
    VkFramebuffer scene_framebuffer_ = VK_NULL_HANDLE;
    // The pass's generation and what the live pass was built for. A rebuild is
    // needed only when the colour format or the sample count moves; the extent is
    // the framebuffer's business.
    uint64_t scene_pass_generation_ = 0;
    VkFormat scene_pass_color_ = VK_FORMAT_UNDEFINED;
    VkSampleCountFlagBits scene_pass_samples_ = VK_SAMPLE_COUNT_1_BIT;
    uint32_t sample_count_ = 1;
    VkSampleCountFlagBits scene_samples_ = VK_SAMPLE_COUNT_1_BIT;
    // The multisampled attachments, alive only above one sample: the colour the
    // pass resolves out of, and the depth it tests against. At one sample they are
    // null and the scene image is the attachment itself. The depth has no resolve
    // -- Vulkan resolves colour, not depth -- so above one sample
    // `scene_depth_view()` answers null and the chain's depth readers bind their
    // own stand-in, exactly as on a device that cannot sample depth at all.
    VkImage scene_msaa_image_ = VK_NULL_HANDLE;
    VmaAllocation scene_msaa_allocation_ = VK_NULL_HANDLE;
    VkImageView scene_msaa_view_ = VK_NULL_HANDLE;  // the sRGB view the pass draws into
    VkImage scene_msaa_depth_image_ = VK_NULL_HANDLE;
    VmaAllocation scene_msaa_depth_allocation_ = VK_NULL_HANDLE;
    VkImageView scene_msaa_depth_view_ = VK_NULL_HANDLE;
    // The present pass's colour format, so its rebuild follows the same rule as
    // the scene's: a resize keeps it, and with it the chain's composite pipelines.
    VkFormat present_pass_color_ = VK_FORMAT_UNDEFINED;

    // The reticle's contrast source: a block of the frame around the screen's
    // centre, copied out of the scene image at the end of a frame and read by
    // `take_frame_tile` two frames later -- one buffer a slot, because the copy
    // is GPU-written and the read is host-side.
    VkBuffer tile_buffer_[context_detail::kFrameSlots] = {};
    VmaAllocation tile_allocation_[context_detail::kFrameSlots] = {};
    void* tile_mapped_[context_detail::kFrameSlots] = {};
    // Per slot: that slot's buffer holds a completed copy once its frame has run.
    bool tile_written_[context_detail::kFrameSlots] = {};
    int32_t tile_width_ = 0;
    int32_t tile_height_ = 0;
    int32_t tile_origin_x_ = 0;
    int32_t tile_origin_y_ = 0;

    // The shot read-back: a host-visible buffer `end_frame` copies the acquired
    // swapchain image into before present, with its extent and whether the last
    // completed frame landed.
    bool capture_enabled_ = false;
    VkBuffer capture_buffer_ = VK_NULL_HANDLE;
    VmaAllocation capture_allocation_ = VK_NULL_HANDLE;
    void* capture_mapped_ = nullptr;
    VkExtent2D capture_extent_{0, 0};
    bool capture_ready_ = false;

    VkPresentModeKHR preferred_present_mode_ = VK_PRESENT_MODE_FIFO_KHR;
    VkPresentModeKHR present_mode_ = VK_PRESENT_MODE_FIFO_KHR;
};

} // namespace vk1

#endif // FARLANDS_VK_CONTEXT_TARGETS_HPP
