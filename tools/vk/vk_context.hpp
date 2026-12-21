#ifndef FARLANDS_VK_CONTEXT_HPP
#define FARLANDS_VK_CONTEXT_HPP

// -----------------------------------------------------------------------------
// V1's Vulkan plumbing: instance, surface, device, swapchain, and two frames in
// flight. This is agent A's file; the rest of tools/vk calls these methods and
// does not reach behind them.
//
// Two frames in flight: the CPU records frame N+1 while the GPU still runs N,
// which roughly halves the wall time the frame loop spends waiting. The cost is
// that every host-written buffer the GPU reads must exist once per slot -- a
// slot's previous use is always two frames back, so its fence wait in
// `begin_frame` is what makes rewriting it safe, with no update-after-bind
// features. `frame_slot()` names the slot the frame being recorded owns;
// everything a subsystem writes per frame is indexed by it.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_allocator.hpp"
#include "tools/vk/vk_presenter.hpp"
#include "tools/vk/vk_scene_stats.hpp"
#include <vulkan/vulkan.h>

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {

class Window;

// What one recorded frame needs. Produced by `Context::begin_frame` and consumed
// by the render device and the scene driver, so this struct is the contract
// between them.
// One frame's copy of the pixels behind the reticle: the scene image's own bytes, still linear
// UNORM, and where they sit on the screen. `rgba_order` is the other byte order, for a machine
// whose scene image is R8G8B8A8 rather than the usual B8G8R8A8.
struct FrameTile {
    const uint8_t* bytes = nullptr;
    int32_t width = 0;
    int32_t height = 0;
    int32_t origin_x = 0;
    int32_t origin_y = 0;
    bool rgba_order = false;
};

struct FrameTarget {
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    uint32_t image_index = 0;
    // The in-flight slot this frame records into: 0 or 1. Subsystems that keep
    // per-frame host-written buffers index them by this (or by `frame_slot()`,
    // which answers the same value for the frame being recorded).
    uint32_t slot = 0;
    VkExtent2D extent{0, 0};
    // Milliseconds the previous frame took, as the timer readout. With vsync on
    // this is the display's period, not the render cost; run with --novsync to
    // make it mean the latter.
    double delta_ms = 0.0;
    // Milliseconds the GPU spent in the previous frame, from timestamp queries.
    // Zero when the device offers no timestamps.
    double gpu_ms = 0.0;
};

class Context {
public:
    // Builds the instance, the surface for `window`, the device, the swapchain,
    // the depth image, the render pass, the framebuffers, the command pool and
    // the frame's synchronisation. False means nothing was left half-made:
    // `destroy()` is still safe to call afterwards. The window is the seam's
    // (vk_window.hpp): its instance extensions and its surface come from it.
    bool create(Window* window, uint32_t width, uint32_t height);
    void destroy();
    // Waits for BOTH slots' frame fences: what a rebuild of the scene target, the post
    // chain, a texture or a skin needs, because either slot's submission may still be
    // reading what is about to change. Never call it inside the frame window -- the slot
    // being recorded has an unsignalled fence and the wait would never return.
    void wait_frame();

    // The slot the frame being recorded owns. Valid from a successful `begin_frame`
    // until `end_frame` submits; outside that window it still answers the last slot
    // used, which is NOT safe to write per-frame resources through.
    [[nodiscard]] uint32_t frame_slot() const { return active_slot_; }
    static constexpr uint32_t kFrameSlots = 2;

    // Waits for the frame's fence, acquires the next image, resets and begins the
    // command buffer, transitions the image, binds the depth image and viewport.
    // False means the swapchain is out of date and nothing should be recorded.
    bool begin_frame(FrameTarget& out);
    // Ends the command buffer, submits, presents, and updates `last_frame_ms`.
    bool end_frame();

    // The scene target: the offscreen image the world draws into, so a post-effect pass
    // can read the frame it is about to change. `begin_frame` opens this pass; the driver
    // closes it with `end_scene_pass`, runs its effect chain, then calls
    // `begin_present_pass` and draws the composite and the HUD into the swapchain image.
    // With no effect the composite is still one textured quad: the scene image is not
    // the presentable one, and the swapchain is what `--shot` reads.
    // `name` labels the interval since the previous mark -- the world pass passes
    // "scene:tail" for the overlay/clouds/viewmodel stretch after its own marks.
    void end_scene_pass(const char* name = "scene");
    void begin_present_pass(const FrameTarget& frame);

    // The reticle's contrast source: the block of the frame around the screen's centre, copied
    // out of the scene image at the end of a frame and read at the start of the next. The mark
    // reads the pixel under each of its own pixels, so one pixel is not enough; the block is
    // copied whole. A frame of age is not perceptible on a reticle, and reading last frame's
    // copy is what keeps this from stalling the GPU on a map. `record` is recorded after
    // `end_scene_pass`; `take` returns false until one frame has been copied.
    void record_frame_tile(VkCommandBuffer cmd);
    [[nodiscard]] bool take_frame_tile(FrameTile& tile);
    [[nodiscard]] VkImageView scene_color_view() const { return scene_view_; }
    [[nodiscard]] VkImage scene_color_image() const { return scene_image_; }
    [[nodiscard]] VkExtent2D scene_extent() const { return extent_; }
    // The scene pass's depth, for a pass after it: the anime's ink is the first reader. The view
    // is written by `end_scene_pass` and left in DEPTH_STENCIL_READ_ONLY_OPTIMAL, which is the
    // layout every chain pass samples it in. Null when this device's depth format has no sampled
    // image feature, so a caller binds its own stand-in and the pass draws as it did before.
    [[nodiscard]] VkImageView scene_depth_view() const {
        return scene_depth_sampled_ ? scene_depth_view_ : VK_NULL_HANDLE;
    }
    [[nodiscard]] VkFormat scene_depth_format() const { return depth_format_; }
    // Hi-Z occlusion's depth source (vk_hiz.*): the image the scene pass just
    // wrote, viewable for sampling -- the multisampled attachment's view above
    // one sample (its usage asks for SAMPLED when the format allows; nothing
    // else reads it), the single-sample view below. Null when the format cannot
    // be sampled, and the pass then stays off.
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

    // The present mode to ASK for when the swapchain is (re)built. FIFO is the
    // default because it is the one mode every surface must support; `--novsync`
    // asks for mailbox (newest frame wins) and falls back to immediate, then fifo.
    void prefer_present_mode(VkPresentModeKHR mode) { preferred_present_mode_ = mode; }
    // The mode actually created, which is not the preferred one when the surface
    // does not offer it.
    VkPresentModeKHR present_mode() const { return present_mode_; }
    // Timestamp queries are created when the device supports them; when they are
    // not, `FrameTarget::gpu_ms` stays zero rather than lying.
    bool has_gpu_timestamps() const { return query_pool_ != VK_NULL_HANDLE; }
    // "name (driver version)" of the chosen device, for the run record: GPU-bound
    // numbers do not travel between parts.
    [[nodiscard]] std::string device_description() const;
    // `--occlusion`: an occlusion query wraps every indirect draw, so a run can say
    // how much of the frame's geometry produces no samples at all -- the draws a
    // Hi-Z pyramid would cull. The pool exists only when asked for; slots are
    // handed out inside the frame and `last_occlusion_results` is the previous
    // frame's read-back, one uint32 of samples per queried draw, in emit order.
    void set_occlusion_probe(bool on) { occlusion_probe_ = on; }
    [[nodiscard]] bool occlusion_probe() const { return occlusion_probe_; }
    [[nodiscard]] VkQueryPool occlusion_pool() const { return occlusion_pool_; }
    // The next free query index in the active slot's range, or UINT32_MAX past
    // kOcclusionSlots -- a caller past the cap draws without a query rather than
    // not at all. Only meaningful inside the frame window.
    [[nodiscard]] uint32_t occlusion_next_slot() {
        return occlusion_slots_used_ < kOcclusionSlots
                   ? occlusion_base_ + occlusion_slots_used_++
                   : UINT32_MAX;
    }
    [[nodiscard]] const std::vector<uint32_t>& last_occlusion_results() const {
        return occlusion_results_;
    }
    // The previous frame's GPU time split into its render passes, in recording order:
    // the scene pass, every post-chain pass that ran, and the present pass.
    [[nodiscard]] const std::vector<GpuPassTime>& last_gpu_passes() const {
        return last_gpu_passes_;
    }
    // Records a timestamp at the current command stream position; the name labels the
    // interval that just ended. Called by `end_scene_pass`, `end_frame` and the post
    // chain at pass boundaries, and inside the scene pass by `draw_world_passes` to
    // split the world draw into its sections. A no-op without timestamp support.
    void record_gpu_pass(const std::string& name);

    // Whether the instance asks for the validation layer. On by default in a debug
    // build, because validation turns a mistake into a named line instead of a
    // black window; `--novalidation` turns it off for a measurement, since the
    // layer's cost lands in wall time and a frame time taken with it on is not the
    // frame time a player would see. Set it before `create()`.
    void set_validation_enabled(bool enabled) { validation_enabled_ = enabled; }

    // Strict: ask the layer for synchronization validation (which names a semaphore or barrier
    // mistake instead of letting a driver tolerate it), and let the count of ERROR messages the
    // layer printed fail the run. Off by default, because sync validation is the slowest thing
    // the layer does and a frame time taken with it on is not a measurement. Set before
    // `create()`, like the flag above.
    void set_validation_strict(bool strict) { validation_strict_ = strict; }

    // Pipeline cache: every `vkCreateGraphicsPipelines` this run makes passes this cache, and when
    // a path is given the cache is loaded before the first pipeline and written back at
    // `destroy()`. Set before `create()`. The path is optional: without one the cache still
    // serves rebuilds inside a run (an MSAA change, a resize that rebuilds a scene pipeline).
    void set_pipeline_cache_path(const std::string& path) { pipeline_cache_path_ = path; }
    [[nodiscard]] VkPipelineCache pipeline_cache() const { return pipeline_cache_; }

    // Recreates the swapchain for a new window size. A no-op when the extent is
    // unchanged, so a driver that calls it every frame is fine.
    void resize(uint32_t width, uint32_t height);

    VkPhysicalDevice physical_device() const { return physical_device_; }
    VkDevice device() const { return device_; }
    // Every buffer and image in the tool comes from this, not from
    // `vkAllocateMemory`: see vk_allocator.hpp for why.
    VmaAllocator allocator() const { return allocator_; }
    VkQueue queue() const { return queue_; }
    // Serializes queue calls with the present thread's vkQueuePresentKHR (and with
    // swapchain teardown). Take it around any vkQueueSubmit on queue().
    std::mutex& queue_call_mutex() { return presenter_.call_mutex; }
    // vkQueueSubmit on queue() under the present-synchronization mutex -- the only
    // way a queue call should be made now that presents run on their own thread.
    VkResult submit(const VkSubmitInfo& info, VkFence fence) {
        std::lock_guard<std::mutex> call(presenter_.call_mutex);
        return vkQueueSubmit(queue_, 1, &info, fence);
    }
    VkRenderPass render_pass() const { return render_pass_; }
    // The offscreen pass the world draws into; a pass drawn with the world (the hand) is
    // built against this one, not the present pass.
    VkRenderPass scene_pass() const { return scene_pass_; }
    // Changes every time the scene pass is DESTROYED AND REBUILT. A render pass depends on its
    // attachments' FORMATS and SAMPLE COUNT, never on their size, so a window resize keeps the
    // pass alive and every pipeline built against it stays valid (`create_scene_resources` says
    // why). Only an MSAA change moves this, and each scene pipeline carries the generation it
    // was built with and rebuilds when it moves. The 11-12 December dumps were the other half of
    // this: a build that recreated the pass on every resize left a stale handle in the hand's
    // pipeline, and the driver faulted reading it.
    uint64_t scene_pass_generation() const { return scene_pass_generation_; }
    // Multisampling of the 3D scene. The scene target takes this count and resolves into the
    // single-sample image the post chain and `--shot` read; the present pass and the HUD stay at
    // one sample, because the HUD is 2D quads an eye never sees a stair edge on.
    uint32_t sample_count() const { return sample_count_; }
    VkSampleCountFlagBits sample_count_flag() const { return scene_samples_; }
    // Rebuilds the scene target at `samples` (1, 2, 4 or 8), clamped to what this device can do
    // for colour AND depth together. Waits for the device to be idle first, so the settings row
    // may call it mid-run; the rebuild bumps `scene_pass_generation` and every scene pipeline
    // follows on its next draw. False when the device cannot do better than one sample, in which
    // case the target stays as it was and the caller should say so.
    bool set_sample_count(uint32_t samples);
    VkExtent2D extent() const { return extent_; }
    VkFormat color_format() const { return color_format_; }
    // `--shot`: while enabled, `end_frame` copies the swapchain image into a host-visible buffer
    // BEFORE presenting it, while the image is still acquired. Copying it after present is a
    // write-after-present: the presentation engine owns the image then. `captured_frame` returns
    // the tightly packed top-down bytes in the swapchain colour format and the extent of the last
    // completed frame, or null before one landed; it stays valid until the next capture or resize.
    void set_frame_capture(bool enabled) { capture_enabled_ = enabled; }
    [[nodiscard]] const uint8_t* captured_frame(VkExtent2D& extent);
    // The family graphics work is submitted on, for a caller that has to make its own
    // one-shot command pool rather than borrow the frame's.
    uint32_t graphics_queue_family() const { return graphics_family_; }
    double last_frame_ms() const { return last_frame_ms_; }
    // The device-local heaps' budget and this process's usage on them, in MiB,
    // from VK_EXT_memory_budget (enabled at device creation when the device
    // offers it). False when the extension is absent or reports no budget --
    // the stats line then says nothing rather than printing a zero that reads
    // as "plenty of room".
    bool device_memory_budget_mb(double& used_mb, double& budget_mb) const;

private:
    // A's own plumbing. The public API above is the part other files depend on.
    bool create_instance(const char* const* required, uint32_t required_count);
    bool create_debug_messenger();
    bool pick_device();
    bool create_device();
    bool create_pipeline_cache();
    void destroy_pipeline_cache();
    bool create_swapchain();
    bool create_depth_resources();
    bool create_render_pass();
    bool create_framebuffers();
    bool create_scene_resources();
    void destroy_scene_resources();
    // Everything the scene target owns EXCEPT the pass: the images, their views, the framebuffer
    // and the reticle's sample. A resize rebuilds this and keeps the pass (see the header).
    void destroy_scene_attachments();
    bool create_frame_objects();
    bool create_query_pool();
    // Reads back the results of the frame `slot` last recorded -- called by
    // `begin_frame` right after that slot's fence has signalled, two frames on.
    void read_gpu_time(uint32_t slot);
    bool ensure_capture_buffer();
    void destroy_swapchain_views();
    bool recreate_swapchain();
    void log_failure(const char* what) const;

    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debug_messenger_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VmaAllocator allocator_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    VkQueue present_queue_ = VK_NULL_HANDLE;
    // Presents run on the presenter's thread; `call_mutex` inside it serializes them
    // against submits on a shared queue and against swapchain teardown.
    Presenter presenter_;
    uint32_t graphics_family_ = ~0u;
    uint32_t present_family_ = ~0u;
    // The chosen device offered VK_EXT_memory_budget, so create_device enabled
    // it and the heap budget query answers real numbers.
    bool memory_budget_ = false;
    VkPipelineCache pipeline_cache_ = VK_NULL_HANDLE;
    std::string pipeline_cache_path_;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat color_format_ = VK_FORMAT_UNDEFINED;
    VkExtent2D extent_{0, 0};
    std::vector<VkImage> images_;
    std::vector<VkImageView> image_views_;

    VkFormat depth_format_ = VK_FORMAT_UNDEFINED;
    VkImage depth_image_ = VK_NULL_HANDLE;
    // A VMA suballocation, not a device memory object of its own: the depth image
    // is rebuilt on every resize, and one allocation per resize is the same leak of
    // the device's 4096 that the surfaces had.
    VmaAllocation depth_allocation_ = VK_NULL_HANDLE;
    VkImageView depth_view_ = VK_NULL_HANDLE;

    VkRenderPass render_pass_ = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> framebuffers_;

    // The scene target's own colour and depth, its pass and its one framebuffer. The depth
    // here is separate from the swapchain pass's: the present pass draws a quad and the HUD,
    // which need no depth test, so only the scene pass takes one.
    VkImage scene_image_ = VK_NULL_HANDLE;
    VmaAllocation scene_allocation_ = VK_NULL_HANDLE;
    VkImageView scene_view_ = VK_NULL_HANDLE;
    VkImageView scene_render_view_ = VK_NULL_HANDLE;  // sRGB view of scene_image_: 3D draw / resolve
    VkImage scene_depth_image_ = VK_NULL_HANDLE;
    VmaAllocation scene_depth_allocation_ = VK_NULL_HANDLE;
    VkImageView scene_depth_view_ = VK_NULL_HANDLE;
    // Whether that depth image was created with SAMPLED usage: `create_scene_resources` asks the
    // format for the feature first, so `scene_depth_view()` answers null rather than binding an
    // image the device cannot sample.
    bool scene_depth_sampled_ = false;
    // The same feature answer before the sample-count gate: the multisampled
    // depth takes SAMPLED usage too, for Hi-Z's texelFetch resolve, so its
    // view is answerable even though `scene_depth_view()` stays null above
    // one sample.
    bool scene_depth_can_sample_ = false;
    VkRenderPass scene_pass_ = VK_NULL_HANDLE;
    VkFramebuffer scene_framebuffer_ = VK_NULL_HANDLE;
    // The pass's generation and what the live pass was built for. A rebuild is needed only when
    // the colour format or the sample count moves; the extent is the framebuffer's business.
    uint64_t scene_pass_generation_ = 0;
    VkFormat scene_pass_color_ = VK_FORMAT_UNDEFINED;
    VkSampleCountFlagBits scene_pass_samples_ = VK_SAMPLE_COUNT_1_BIT;
    uint32_t sample_count_ = 1;
    VkSampleCountFlagBits scene_samples_ = VK_SAMPLE_COUNT_1_BIT;
    // The multisampled attachments, alive only above one sample: the colour the pass resolves
    // out of, and the depth it tests against. At one sample they are null and the scene image is
    // the attachment itself. The depth has no resolve -- Vulkan resolves colour, not depth -- so
    // above one sample `scene_depth_view()` answers null and the chain's depth readers bind
    // their own stand-in, exactly as they do on a device that cannot sample depth at all.
    VkImage scene_msaa_image_ = VK_NULL_HANDLE;
    VmaAllocation scene_msaa_allocation_ = VK_NULL_HANDLE;
    VkImageView scene_msaa_view_ = VK_NULL_HANDLE;  // the sRGB view the pass draws into
    VkImage scene_msaa_depth_image_ = VK_NULL_HANDLE;
    VmaAllocation scene_msaa_depth_allocation_ = VK_NULL_HANDLE;
    VkImageView scene_msaa_depth_view_ = VK_NULL_HANDLE;
    // The present pass's colour format, so its rebuild follows the same rule as the scene's: a
    // resize keeps it, and with it the chain's composite pipelines.
    VkFormat present_pass_color_ = VK_FORMAT_UNDEFINED;
    // The reticle's contrast source: a block of the frame around the screen's centre, copied
    // out of the scene image at the end of a frame and read by `take_frame_tile` two frames
    // later -- one buffer a slot, because the copy is GPU-written and the read is host-side.
    VkBuffer tile_buffer_[kFrameSlots] = {};
    VmaAllocation tile_allocation_[kFrameSlots] = {};
    void* tile_mapped_[kFrameSlots] = {};
    // Per slot: that slot's buffer holds a completed copy once its frame has run.
    bool tile_written_[kFrameSlots] = {};
    int32_t tile_width_ = 0;
    int32_t tile_height_ = 0;
    int32_t tile_origin_x_ = 0;
    int32_t tile_origin_y_ = 0;

    VkCommandPool command_pool_ = VK_NULL_HANDLE;
    // One command buffer, one acquire semaphore and one fence a slot: `begin_frame`
    // waits the slot's fence before recording into it, which is what makes every
    // per-frame host write to that slot's resources safe.
    VkCommandBuffer command_buffers_[kFrameSlots] = {};
    VkCommandBuffer command_buffer_ = VK_NULL_HANDLE;  // command_buffers_[active_slot_]
    VkSemaphore image_available_[kFrameSlots] = {};
    // One a swapchain image, not one for the run: the present engine may still be waiting on the
    // semaphore of an image whose frame has already completed, and the frame fence proves nothing
    // about that. `render_finished_[i]` belongs to `images_[i]`; it is created and destroyed with
    // the swapchain, so a rebuild resizes it with the image list.
    std::vector<VkSemaphore> render_finished_;
    VkFence in_flight_[kFrameSlots] = {};
    // One ordering semaphore a slot, ping-ponged between consecutive submissions:
    // each submit waits the semaphore the PREVIOUS submit signalled and signals
    // its own slot's. Same-queue submissions already execute in order, so this
    // orders nothing the hardware would not -- it makes the dependency explicit
    // so the validation layer does not flag the shared scene/post targets the
    // two in-flight frames both write as WRITE_AFTER_WRITE hazards.
    VkSemaphore order_available_[kFrameSlots] = {};
    // The slot whose submit signalled `order_available_` most recently, or -1
    // before the first frame. The next submit waits exactly that semaphore, so
    // each one is signalled once and waited once.
    int last_submit_slot_ = -1;
    // `next_slot_` is the slot the next `begin_frame` records into; `active_slot_` is the one
    // the frame being recorded owns, and `frame_slot()` answers it.
    uint32_t next_slot_ = 0;
    uint32_t active_slot_ = 0;
    // The image `begin_frame` acquired; `end_frame` presents exactly this one.
    uint32_t current_image_ = 0;

    // The shot read-back: a host-visible buffer `end_frame` copies the acquired swapchain
    // image into before present, with its extent and whether the last completed frame landed.
    bool capture_enabled_ = false;
    VkBuffer capture_buffer_ = VK_NULL_HANDLE;
    VmaAllocation capture_allocation_ = VK_NULL_HANDLE;
    void* capture_mapped_ = nullptr;
    VkExtent2D capture_extent_{0, 0};
    bool capture_ready_ = false;

    // The window size the driver last asked for, and whether the swapchain has to
    // be rebuilt to match it. Rebuilds happen at `begin_frame`, before anything is
    // recorded: a rebuild after an acquire would abandon a signalled semaphore.
    uint32_t pending_width_ = 0;
    uint32_t pending_height_ = 0;
    bool rebuild_wanted_ = false;

    std::chrono::steady_clock::time_point last_frame_time_{};
    double last_frame_ms_ = 0.0;

    // GPU timing: one timestamp pair per render pass, plus the frame's start timestamp, all
    // read back after the frame's fence has signalled. The pool holds a slot's worth of
    // queries a frame slot, at `slot * kGpuQuerySlots`; `gpu_query_count_` is the live
    // counter while a frame records, `gpu_query_count_done_[slot]` what it wrote.
    static constexpr uint32_t kGpuQuerySlots = 24;
    VkQueryPool query_pool_ = VK_NULL_HANDLE;
    double timestamp_period_ms_ = 0.0;
    double last_frame_gpu_ms_ = 0.0;
    bool gpu_time_pending_[kFrameSlots] = {};
    uint32_t gpu_query_count_done_[kFrameSlots] = {};
    // How many query slots the frame being (or last) recorded wrote, and the interval names
    // for slots 1..count-1 -- one list a slot, because a slot's results are read two frames
    // after its names were recorded. `last_gpu_passes_` is the previous frame's read-back.
    uint32_t gpu_query_count_ = 0;
    std::vector<std::string> gpu_pass_names_[kFrameSlots];
    std::vector<GpuPassTime> last_gpu_passes_;

    // Occlusion probe: kCommandCapacity * kPassCount of vk_indirect.hpp is the most
    // draws one frame can emit, so the pool holds that a slot: `occlusion_base_` is the
    // active slot's first query index and `occlusion_slots_used_` counts within it.
    static constexpr uint32_t kOcclusionSlots = 131072;
    bool occlusion_probe_ = false;
    VkQueryPool occlusion_pool_ = VK_NULL_HANDLE;
    uint32_t occlusion_base_ = 0;
    uint32_t occlusion_slots_used_ = 0;
    // The count end_frame recorded for each slot's in-flight frame; the read-back uses it
    // because begin_frame resets the live counter before the results are read.
    uint32_t occlusion_result_count_[kFrameSlots] = {};
    bool occlusion_pending_[kFrameSlots] = {};
    std::vector<uint32_t> occlusion_results_;

    VkPresentModeKHR preferred_present_mode_ = VK_PRESENT_MODE_FIFO_KHR;
    VkPresentModeKHR present_mode_ = VK_PRESENT_MODE_FIFO_KHR;

    // Asked for, not guaranteed: a machine without the layer installed falls back
    // to an instance with no layers, and `create_instance` says so on stderr.
    // Off by default in a release build (`NDEBUG`, which is what `scons v1` compiles), because the
    // layer's cost lands in wall time there; `--validate-strict` turns it on regardless, and is
    // how a CI leg asks a release build to validate.
#ifdef NDEBUG
    bool validation_enabled_ = false;
#else
    bool validation_enabled_ = true;
#endif
    bool validation_strict_ = false;
};

// How many ERROR messages the validation layer printed this run. A warning is a smell, an error is
// a mistake the spec calls out, so only the second is counted; `--validate-strict` turns a non-zero
// count into a failing exit code. The counter is the process's, not a Context's, because the layer
// outlives the object that asked for it -- a destroy-path message still lands here.
[[nodiscard]] int32_t validation_error_count();

// False when a strict run asked for the layer and never got one (the SDK's layer is not installed,
// or this is a build with validation compiled out). The error count is zero either way, so a caller
// that wants to fail a run on validation has to ask this as well or it reports a pass it never
// checked.
[[nodiscard]] bool validation_layer_present();

} // namespace vk1

#endif // FARLANDS_VK_CONTEXT_HPP
