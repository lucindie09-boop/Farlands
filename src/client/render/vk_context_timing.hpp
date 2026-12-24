#ifndef FARLANDS_VK_CONTEXT_TIMING_HPP
#define FARLANDS_VK_CONTEXT_TIMING_HPP

// -----------------------------------------------------------------------------
// The GPU's own clock: the timestamp query pool that splits a frame into its
// render passes, and the occlusion query pool `--occlusion` wraps every indirect
// draw in. Both are read back two frames late, once the slot's fence has
// signalled -- the same slot discipline the frame's host-written buffers use.
// `Context::begin_frame`/`end_frame`/`record_gpu_pass` drive it; nothing here
// knows the window, the swapchain or the command buffer's owner.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_context_internal.hpp"
#include "src/client/render/vk_scene_stats.hpp"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {

class ContextTiming {
public:
    // `--occlusion`: an occlusion query wraps every indirect draw, so a run can
    // say how much of the frame's geometry produces no samples at all. The pool
    // exists only when asked for; set before `create_pools`.
    void set_occlusion_probe(bool on) { occlusion_probe_ = on; }
    [[nodiscard]] bool occlusion_probe() const { return occlusion_probe_; }

    // Creates the timestamp pool when the device supports timestamps, and the
    // occlusion pool when the probe is on. Timing is a report, not a reason to
    // have no window: a device without timestamps or a failed pool answers with
    // the pools null and the run reports wall time only.
    bool create_pools(VkDevice device, VkPhysicalDevice physical_device);
    void destroy(VkDevice device);

    // Timestamp queries are created when the device supports them; when they are
    // not, `FrameTarget::gpu_ms` stays zero rather than lying.
    [[nodiscard]] bool has_timestamps() const { return query_pool_ != VK_NULL_HANDLE; }
    [[nodiscard]] VkQueryPool occlusion_pool() const { return occlusion_pool_; }
    [[nodiscard]] double last_gpu_ms() const { return last_frame_gpu_ms_; }
    // The previous frame's GPU time split into its render passes, in recording
    // order: the scene pass, every post-chain pass that ran, and the present pass.
    [[nodiscard]] const std::vector<GpuPassTime>& last_gpu_passes() const {
        return last_gpu_passes_;
    }
    // The previous frame's occlusion read-back: one uint32 of samples per
    // queried draw, in emit order.
    [[nodiscard]] const std::vector<uint32_t>& last_occlusion_results() const {
        return occlusion_results_;
    }

    // The frame-slot bracket `begin_frame`/`end_frame`/`read` share. `begin_slot`
    // resets the slot's query ranges and writes the frame's start timestamp;
    // `record_pass` writes the timestamp that closes the pass being ended;
    // `end_slot` marks the slot's results pending for the read two frames on;
    // `read_slot` is that read, called once the slot's fence has signalled.
    void begin_slot(VkCommandBuffer cmd, uint32_t slot);
    void record_pass(VkCommandBuffer cmd, uint32_t slot, const std::string& name);
    void end_slot(uint32_t slot);
    void read_slot(VkDevice device, uint32_t slot);

    // The next free occlusion query index in `slot`'s range, or UINT32_MAX past
    // kOcclusionSlots -- a caller past the cap draws without a query rather than
    // not at all. Only meaningful inside the frame window.
    [[nodiscard]] uint32_t next_occlusion_slot(uint32_t slot) {
        return occlusion_used_[slot] < context_detail::kOcclusionSlots
                   ? slot * context_detail::kOcclusionSlots + occlusion_used_[slot]++
                   : UINT32_MAX;
    }

private:
    VkQueryPool query_pool_ = VK_NULL_HANDLE;
    VkQueryPool occlusion_pool_ = VK_NULL_HANDLE;
    double timestamp_period_ms_ = 0.0;
    double last_frame_gpu_ms_ = 0.0;
    bool gpu_time_pending_[context_detail::kFrameSlots] = {};
    uint32_t gpu_query_count_done_[context_detail::kFrameSlots] = {};
    // How many query slots the frame being (or last) recorded wrote, and the
    // interval names for slots 1..count-1 -- one list a slot, because a slot's
    // results are read two frames after its names were recorded.
    uint32_t gpu_query_count_ = 0;
    std::vector<std::string> gpu_pass_names_[context_detail::kFrameSlots];
    std::vector<GpuPassTime> last_gpu_passes_;
    bool occlusion_probe_ = false;
    // The count end_slot recorded for each slot's in-flight frame; the read-back
    // uses it because begin_slot resets the live counter before results are read.
    uint32_t occlusion_result_count_[context_detail::kFrameSlots] = {};
    uint32_t occlusion_used_[context_detail::kFrameSlots] = {};
    bool occlusion_pending_[context_detail::kFrameSlots] = {};
    std::vector<uint32_t> occlusion_results_;
};

} // namespace vk1

#endif // FARLANDS_VK_CONTEXT_TIMING_HPP
