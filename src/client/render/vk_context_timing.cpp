// -----------------------------------------------------------------------------
// ContextTiming: the GPU's own clock. One timestamp pair per render pass plus
// the frame's start timestamp, and -- with `--occlusion` -- one occlusion query
// per indirect draw. Both are read back two frames late, once the slot's fence
// has signalled, which is the same slot discipline the frame's host-written
// buffers use.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_context_timing.hpp"

#include <cstdio>

namespace vk1 {

bool ContextTiming::create_pools(VkDevice device, VkPhysicalDevice physical_device) {
    if (device == VK_NULL_HANDLE || physical_device == VK_NULL_HANDLE) {
        return true;
    }
    if (occlusion_probe_) {
        VkQueryPoolCreateInfo occlusion{};
        occlusion.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        occlusion.queryType = VK_QUERY_TYPE_OCCLUSION;
        occlusion.queryCount = context_detail::kOcclusionSlots * context_detail::kFrameSlots;
        if (vkCreateQueryPool(device, &occlusion, nullptr, &occlusion_pool_)
            != VK_SUCCESS) {
            occlusion_pool_ = VK_NULL_HANDLE;
            context_detail::log_failure("vkCreateQueryPool (occlusion)");
        }
    }
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical_device, &properties);
    if (properties.limits.timestampComputeAndGraphics == VK_FALSE
        || properties.limits.timestampPeriod == 0.0f) {
        std::fprintf(stderr, "vulkan_v1: no GPU timestamps on this device; reporting wall time only\n");
        return true;
    }
    VkQueryPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = context_detail::kGpuQuerySlots * context_detail::kFrameSlots;
    if (vkCreateQueryPool(device, &info, nullptr, &query_pool_) != VK_SUCCESS) {
        query_pool_ = VK_NULL_HANDLE;
        context_detail::log_failure("vkCreateQueryPool");
        return true;  // timing is a report, not a reason to have no window
    }
    // timestampPeriod is nanoseconds per tick.
    timestamp_period_ms_ = static_cast<double>(properties.limits.timestampPeriod) / 1.0e6;
    return true;
}

void ContextTiming::destroy(VkDevice device) {
    if (device != VK_NULL_HANDLE) {
        if (query_pool_ != VK_NULL_HANDLE) {
            vkDestroyQueryPool(device, query_pool_, nullptr);
        }
        if (occlusion_pool_ != VK_NULL_HANDLE) {
            vkDestroyQueryPool(device, occlusion_pool_, nullptr);
        }
    }
    query_pool_ = VK_NULL_HANDLE;
    occlusion_pool_ = VK_NULL_HANDLE;
    last_frame_gpu_ms_ = 0.0;
    gpu_query_count_ = 0;
    for (uint32_t slot = 0; slot < context_detail::kFrameSlots; ++slot) {
        gpu_time_pending_[slot] = false;
        occlusion_pending_[slot] = false;
        occlusion_used_[slot] = 0;
        occlusion_result_count_[slot] = 0;
        gpu_query_count_done_[slot] = 0;
        gpu_pass_names_[slot].clear();
    }
    last_gpu_passes_.clear();
    occlusion_results_.clear();
}

void ContextTiming::begin_slot(VkCommandBuffer cmd, uint32_t slot) {
    // Slot's queries: this slot's range of each pool. Each render pass's end writes the
    // next slot (`record_pass`), so consecutive differences are the frame's GPU
    // time and its per-pass split.
    gpu_pass_names_[slot].clear();
    gpu_query_count_ = 0;
    if (query_pool_ != VK_NULL_HANDLE) {
        const uint32_t base = slot * context_detail::kGpuQuerySlots;
        vkCmdResetQueryPool(cmd, query_pool_, base, context_detail::kGpuQuerySlots);
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, query_pool_, base);
        gpu_query_count_ = 1;
    }
    if (occlusion_pool_ != VK_NULL_HANDLE) {
        const uint32_t base = slot * context_detail::kOcclusionSlots;
        vkCmdResetQueryPool(cmd, occlusion_pool_, base, context_detail::kOcclusionSlots);
        occlusion_used_[slot] = 0;
    }
}

void ContextTiming::record_pass(VkCommandBuffer cmd, uint32_t slot,
                                const std::string& name) {
    if (query_pool_ == VK_NULL_HANDLE || cmd == VK_NULL_HANDLE ||
        gpu_query_count_ >= context_detail::kGpuQuerySlots) {
        return;
    }
    // Bottom of pipe: the timestamp lands when the pass being closed has finished, so the
    // gap to the next pass's timestamp is that pass's own GPU time. The slot's
    // queries live at `slot * kGpuQuerySlots` in the pool.
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, query_pool_,
                        slot * context_detail::kGpuQuerySlots + gpu_query_count_);
    gpu_pass_names_[slot].push_back(name);
    ++gpu_query_count_;
}

void ContextTiming::end_slot(uint32_t slot) {
    gpu_time_pending_[slot] = query_pool_ != VK_NULL_HANDLE && gpu_query_count_ >= 2;
    gpu_query_count_done_[slot] = gpu_query_count_;
    occlusion_pending_[slot] =
        occlusion_pool_ != VK_NULL_HANDLE && occlusion_used_[slot] > 0;
    occlusion_result_count_[slot] = occlusion_used_[slot];
}

// Reads back the results of the frame `slot` last recorded, called by `begin_frame`
// right after that slot's fence has signalled. WAIT_BIT is not needed and would stall
// on a driver that retired the fence slightly ahead of the writes; a failed read
// leaves the last value alone and is not fatal.
void ContextTiming::read_slot(VkDevice device, uint32_t slot) {
    if (query_pool_ != VK_NULL_HANDLE && gpu_time_pending_[slot]) {
        const uint32_t count = gpu_query_count_done_[slot];
        const uint32_t base = slot * context_detail::kGpuQuerySlots;
        uint64_t stamps[context_detail::kGpuQuerySlots] = {};
        const VkResult result = vkGetQueryPoolResults(
            device, query_pool_, base, count, count * sizeof(uint64_t), stamps,
            sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
        if (result == VK_SUCCESS && count >= 2) {
            if (stamps[count - 1] > stamps[0]) {
                last_frame_gpu_ms_ =
                    static_cast<double>(stamps[count - 1] - stamps[0]) * timestamp_period_ms_;
            }
            last_gpu_passes_.clear();
            // `gpu_pass_names_[slot][i]` is the pass between stamps i and i+1.
            const uint32_t intervals = count - 1;
            for (uint32_t i = 0; i < intervals; ++i) {
                GpuPassTime pass;
                pass.name = i < gpu_pass_names_[slot].size() ? gpu_pass_names_[slot][i]
                                                            : std::string("pass");
                pass.ms = stamps[i + 1] > stamps[i]
                              ? static_cast<double>(stamps[i + 1] - stamps[i]) *
                                    timestamp_period_ms_
                              : 0.0;
                last_gpu_passes_.push_back(pass);
            }
        }
        gpu_time_pending_[slot] = false;
    }
    // The occlusion pool's results for the frame whose fence just signalled: one
    // uint32 of samples per queried draw, in the order the device emitted them.
    if (occlusion_pool_ != VK_NULL_HANDLE && occlusion_pending_[slot]) {
        const uint32_t count = occlusion_result_count_[slot];
        occlusion_results_.assign(count, 0);
        vkGetQueryPoolResults(device, occlusion_pool_, slot * context_detail::kOcclusionSlots,
                              count, count * sizeof(uint32_t), occlusion_results_.data(),
                              sizeof(uint32_t), 0);
        occlusion_pending_[slot] = false;
    }
}

} // namespace vk1
