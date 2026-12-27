#ifndef FARLANDS_VK_CONTEXT_HPP
#define FARLANDS_VK_CONTEXT_HPP

// -----------------------------------------------------------------------------
// V1's Vulkan plumbing, as the router: `create`/`destroy` orchestrate the three
// parts that own the state -- `ContextDevice` (vk_context_device.hpp: instance,
// surface, device, queues, allocator, pipeline cache), `ContextTargets`
// (vk_context_targets.hpp: swapchain, depth, passes, framebuffers, the scene
// target and the two host read-backs) and `ContextTiming`
// (vk_context_timing.hpp: the timestamp and occlusion query pools). What stays
// here is the frame itself: two frames in flight, the command buffers, the
// per-slot fences and semaphores, and `begin_frame`/`end_frame`.
//
// Two frames in flight: the CPU records frame N+1 while the GPU still runs N,
// which roughly halves the wall time the frame loop spends waiting. The cost is
// that every host-written buffer the GPU reads must exist once per slot -- a
// slot's previous use is always two frames back, so its fence wait in
// `begin_frame` is what makes rewriting it safe, with no update-after-bind
// features. `frame_slot()` names the slot the frame being recorded owns;
// everything a subsystem writes per frame is indexed by it.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context_device.hpp"
#include "src/client/render/vk_context_internal.hpp"
#include "src/client/render/vk_context_targets.hpp"
#include "src/client/render/vk_context_timing.hpp"
#include "src/client/render/vk_presenter.hpp"
#include "src/client/render/vk_scene_stats.hpp"
#include <vulkan/vulkan.h>

#include <chrono>
#include <cstdint>
#include <mutex>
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
    static constexpr uint32_t kFrameSlots = context_detail::kFrameSlots;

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
    [[nodiscard]] VkImageView scene_color_view() const { return targets_.scene_color_view(); }
    [[nodiscard]] VkImage scene_color_image() const { return targets_.scene_color_image(); }
    [[nodiscard]] VkExtent2D scene_extent() const { return targets_.extent(); }
    // The scene pass's depth, for a pass after it: the anime's ink is the first reader. The view
    // is written by `end_scene_pass` and left in DEPTH_STENCIL_READ_ONLY_OPTIMAL, which is the
    // layout every chain pass samples it in. Null when this device's depth format has no sampled
    // image feature, so a caller binds its own stand-in and the pass draws as it did before.
    [[nodiscard]] VkImageView scene_depth_view() const { return targets_.scene_depth_view(); }
    [[nodiscard]] VkFormat scene_depth_format() const { return targets_.scene_depth_format(); }
    // Hi-Z occlusion's depth source (vk_hiz.*): the image the scene pass just
    // wrote, viewable for sampling -- the multisampled attachment's view above
    // one sample (its usage asks for SAMPLED when the format allows; nothing
    // else reads it), the single-sample view below. Null when the format cannot
    // be sampled, and the pass then stays off.
    [[nodiscard]] VkImageView hiz_depth_view() const { return targets_.hiz_depth_view(); }
    [[nodiscard]] VkImage hiz_depth_image() const { return targets_.hiz_depth_image(); }

    // The present mode to ASK for when the swapchain is (re)built. FIFO is the
    // default because it is the one mode every surface must support; `--novsync`
    // asks for mailbox (newest frame wins) and falls back to immediate, then fifo.
    void prefer_present_mode(VkPresentModeKHR mode) { targets_.prefer_present_mode(mode); }
    // The mode actually created, which is not the preferred one when the surface
    // does not offer it.
    VkPresentModeKHR present_mode() const { return targets_.present_mode(); }
    // Timestamp queries are created when the device supports them; when they are
    // not, `FrameTarget::gpu_ms` stays zero rather than lying.
    bool has_gpu_timestamps() const { return timing_.has_timestamps(); }
    // Sticky once any queue, swapchain, acquire or fence call answers
    // VK_ERROR_DEVICE_LOST: the device is gone for good, so the frame loop leaves
    // and the run saves what it can and exits nonzero rather than spin on a dead
    // device. `begin_frame`'s false still means only "skip this frame".
    [[nodiscard]] bool device_lost() const { return device_lost_; }
    // The test hook for the above: `--lose-device N` sets it on the Nth presented
    // frame so the exit path can be exercised on a healthy driver.
    void debug_lose_device() { device_lost_ = true; }
    // "name (driver version)" of the chosen device, for the run record: GPU-bound
    // numbers do not travel between parts.
    [[nodiscard]] std::string device_description() const {
        return device_.device_description();
    }
    // The adapter's own name and vendor for the F3 SPECS section.
    [[nodiscard]] std::string device_name() const { return device_.device_name(); }
    [[nodiscard]] std::string device_vendor() const { return device_.device_vendor(); }
    // `--occlusion`: an occlusion query wraps every indirect draw, so a run can say
    // how much of the frame's geometry produces no samples at all -- the draws a
    // Hi-Z pyramid would cull. The pool exists only when asked for; slots are
    // handed out inside the frame and `last_occlusion_results` is the previous
    // frame's read-back, one uint32 of samples per queried draw, in emit order.
    void set_occlusion_probe(bool on) { timing_.set_occlusion_probe(on); }
    [[nodiscard]] bool occlusion_probe() const { return timing_.occlusion_probe(); }
    [[nodiscard]] VkQueryPool occlusion_pool() const { return timing_.occlusion_pool(); }
    // The next free query index in the active slot's range, or UINT32_MAX past
    // kOcclusionSlots -- a caller past the cap draws without a query rather than
    // not at all. Only meaningful inside the frame window.
    [[nodiscard]] uint32_t occlusion_next_slot() {
        return timing_.next_occlusion_slot(active_slot_);
    }
    [[nodiscard]] const std::vector<uint32_t>& last_occlusion_results() const {
        return timing_.last_occlusion_results();
    }
    // The previous frame's GPU time split into its render passes, in recording order:
    // the scene pass, every post-chain pass that ran, and the present pass.
    [[nodiscard]] const std::vector<GpuPassTime>& last_gpu_passes() const {
        return timing_.last_gpu_passes();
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
    void set_validation_enabled(bool enabled) { device_.set_validation_enabled(enabled); }

    // Strict: ask the layer for synchronization validation (which names a semaphore or barrier
    // mistake instead of letting a driver tolerate it), and let the count of ERROR messages the
    // layer printed fail the run. Off by default, because sync validation is the slowest thing
    // the layer does and a frame time taken with it on is not a measurement. Set before
    // `create()`, like the flag above.
    void set_validation_strict(bool strict) { device_.set_validation_strict(strict); }

    // Pipeline cache: every `vkCreateGraphicsPipelines` this run makes passes this cache, and when
    // a path is given the cache is loaded before the first pipeline and written back at
    // `destroy()`. Set before `create()`. The path is optional: without one the cache still
    // serves rebuilds inside a run (an MSAA change, a resize that rebuilds a scene pipeline).
    void set_pipeline_cache_path(const std::string& path) {
        device_.set_pipeline_cache_path(path);
    }
    [[nodiscard]] VkPipelineCache pipeline_cache() const { return device_.pipeline_cache(); }

    // Recreates the swapchain for a new window size. A no-op when the extent is
    // unchanged, so a driver that calls it every frame is fine.
    void resize(uint32_t width, uint32_t height) { targets_.resize(width, height); }

    [[nodiscard]] VkPhysicalDevice physical_device() const {
        return device_.physical_device();
    }
    [[nodiscard]] VkDevice device() const { return device_.device(); }
    // Every buffer and image in the tool comes from this, not from
    // `vkAllocateMemory`: see vk_allocator.hpp for why.
    [[nodiscard]] VmaAllocator allocator() const { return device_.allocator(); }
    [[nodiscard]] VkQueue queue() const { return device_.queue(); }
    // Serializes queue calls with the present thread's vkQueuePresentKHR (and with
    // swapchain teardown). Take it around any vkQueueSubmit on queue().
    std::mutex& queue_call_mutex() { return presenter_.call_mutex; }
    // vkQueueSubmit on queue() under the present-synchronization mutex -- the only
    // way a queue call should be made now that presents run on their own thread.
    VkResult submit(const VkSubmitInfo& info, VkFence fence) {
        std::lock_guard<std::mutex> call(presenter_.call_mutex);
        return vkQueueSubmit(device_.queue(), 1, &info, fence);
    }
    [[nodiscard]] VkRenderPass render_pass() const { return targets_.render_pass(); }
    // The offscreen pass the world draws into; a pass drawn with the world (the hand) is
    // built against this one, not the present pass.
    [[nodiscard]] VkRenderPass scene_pass() const { return targets_.scene_pass(); }
    // Changes every time the scene pass is DESTROYED AND REBUILT. A render pass depends on its
    // attachments' FORMATS and SAMPLE COUNT, never on their size, so a window resize keeps the
    // pass alive and every pipeline built against it stays valid (`create_scene_resources` says
    // why). Only an MSAA change moves this, and each scene pipeline carries the generation it
    // was built with and rebuilds when it moves. The 11-12 December dumps were the other half of
    // this: a build that recreated the pass on every resize left a stale handle in the hand's
    // pipeline, and the driver faulted reading it.
    [[nodiscard]] uint64_t scene_pass_generation() const {
        return targets_.scene_pass_generation();
    }
    // Multisampling of the 3D scene. The scene target takes this count and resolves into the
    // single-sample image the post chain and `--shot` read; the present pass and the HUD stay at
    // one sample, because the HUD is 2D quads an eye never sees a stair edge on.
    [[nodiscard]] uint32_t sample_count() const { return targets_.sample_count(); }
    [[nodiscard]] VkSampleCountFlagBits sample_count_flag() const {
        return targets_.sample_count_flag();
    }
    // Rebuilds the scene target at `samples` (1, 2, 4 or 8), clamped to what this device can do
    // for colour AND depth together. Waits for the device to be idle first, so the settings row
    // may call it mid-run; the rebuild bumps `scene_pass_generation` and every scene pipeline
    // follows on its next draw. False when the device cannot do better than one sample, in which
    // case the target stays as it was and the caller should say so.
    bool set_sample_count(uint32_t samples);
    [[nodiscard]] VkExtent2D extent() const { return targets_.extent(); }
    [[nodiscard]] VkFormat color_format() const { return targets_.color_format(); }
    // `--shot`: while enabled, `end_frame` copies the swapchain image into a host-visible buffer
    // BEFORE presenting it, while the image is still acquired. Copying it after present is a
    // write-after-present: the presentation engine owns the image then. `captured_frame` returns
    // the tightly packed top-down bytes in the swapchain colour format and the extent of the last
    // completed frame, or null before one landed; it stays valid until the next capture or resize.
    void set_frame_capture(bool enabled) { targets_.set_frame_capture(enabled); }
    [[nodiscard]] const uint8_t* captured_frame(VkExtent2D& extent) {
        return targets_.captured_frame(extent);
    }
    // The family graphics work is submitted on, for a caller that has to make its own
    // one-shot command pool rather than borrow the frame's.
    [[nodiscard]] uint32_t graphics_queue_family() const {
        return device_.graphics_family();
    }
    double last_frame_ms() const { return last_frame_ms_; }
    // The milliseconds this frame's CPU spent blocked on the GPU or the present:
    // begin_frame's slot-fence wait and swapchain-acquire retries, and end_frame's
    // presenter backpressure. The frame loop subtracts it from its CPU-work measure
    // so "CPU time" and "GPU time" on the debug screen do not count the same stall
    // twice -- the wait IS the GPU's busy time seen from the host.
    double frame_gpu_wait_ms() const { return frame_gpu_wait_ms_; }
    // The device adds its own GPU-bound stalls to the same ledger: the upload
    // path's fence waits live in VulkanRenderDevice, outside begin/end_frame.
    void add_frame_gpu_wait_ms(double ms) { frame_gpu_wait_ms_ += ms; }
    // Read-and-clear: the frame loop takes the ledger once per iteration, after
    // end_frame, so waits raised anywhere in the window -- update()'s mesh clears
    // included -- are this frame's, not the next begin_frame's to wipe.
    double take_frame_gpu_wait_ms() {
        const double waited = frame_gpu_wait_ms_;
        frame_gpu_wait_ms_ = 0.0;
        return waited;
    }
    // The device-local heaps' budget and this process's usage on them, in MiB,
    // from VK_EXT_memory_budget (enabled at device creation when the device
    // offers it). False when the extension is absent or reports no budget --
    // the stats line then says nothing rather than printing a zero that reads
    // as "plenty of room".
    bool device_memory_budget_mb(double& used_mb, double& budget_mb) const {
        return device_.device_memory_budget_mb(used_mb, budget_mb);
    }

private:
    // The three parts borrow the frame's fences, the presenter and each other's
    // handles through `owner_`, so they are friends: the state they own moved,
    // the frame context did not.
    friend class ContextDevice;
    friend class ContextTargets;
    friend class ContextTiming;

    // The frame's own objects: command pool and buffers, the per-slot acquire and
    // ordering semaphores and fences. The present semaphores belong to the
    // swapchain (`ContextTargets`), because their number follows the image count.
    bool create_frame_objects();
    // One failure line for a Vulkan call that returned `result`; on
    // VK_ERROR_DEVICE_LOST it also raises the sticky flag `device_lost()`
    // reports. Always returns false, so a call site stays `return fail(...)`.
    bool fail(const char* what, VkResult result);
    // A frame that fails after its acquire leaves `image_available_[slot]`
    // signaled with no submit left to wait on it; the slot's next acquire would
    // then reuse a signaled semaphore, which is invalid. Recreate it unsignaled.
    void reset_acquire_semaphore(uint32_t slot);

    VkCommandPool command_pool_ = VK_NULL_HANDLE;
    // One command buffer, one acquire semaphore and one fence a slot: `begin_frame`
    // waits the slot's fence before recording into it, which is what makes every
    // per-frame host write to that slot's resources safe.
    VkCommandBuffer command_buffers_[kFrameSlots] = {};
    VkCommandBuffer command_buffer_ = VK_NULL_HANDLE;  // command_buffers_[active_slot_]
    VkSemaphore image_available_[kFrameSlots] = {};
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
    // Set by `fail` on VK_ERROR_DEVICE_LOST and never cleared: the device cannot
    // come back inside this Context's lifetime.
    bool device_lost_ = false;
    // `next_slot_` is the slot the next `begin_frame` records into; `active_slot_` is the one
    // the frame being recorded owns, and `frame_slot()` answers it.
    uint32_t next_slot_ = 0;
    uint32_t active_slot_ = 0;
    // The image `begin_frame` acquired; `end_frame` presents exactly this one.
    uint32_t current_image_ = 0;

    std::chrono::steady_clock::time_point last_frame_time_{};
    double last_frame_ms_ = 0.0;
    // Accumulated across the frame's update/begin/end until the loop's
    // `take_frame_gpu_wait_ms` clears it. See `frame_gpu_wait_ms()`.
    double frame_gpu_wait_ms_ = 0.0;

    // Presents run on the presenter's thread; `call_mutex` inside it serializes them
    // against submits on a shared queue and against swapchain teardown.
    Presenter presenter_;

    // The state the three parts own: see their headers. `targets_` is constructed
    // with `this` so a rebuild can wait on the frame fences and drain the presenter.
    ContextDevice device_;
    ContextTargets targets_{this};
    ContextTiming timing_;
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
