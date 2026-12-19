#include "tools/vk/vk_context.hpp"

#include <chrono>
#include <cstdio>
#include <thread>

// -----------------------------------------------------------------------------
// V1's context, part three: one frame, recorded, submitted and presented.
//
// One frame in flight, so the whole of the synchronisation is: wait the fence,
// acquire (image_available), record, submit (wait image_available, signal
// render_finished), present (wait render_finished). Anything cleverer would be a
// second frame's worth of state for a driver that draws a fixed neighbourhood.
// -----------------------------------------------------------------------------

namespace vk1 {

namespace {

// A dark sky. A missing chunk then reads as a bug rather than as the background,
// which is the whole of V1's debugging story.
VkClearValue clear_color() {
    VkClearValue value{};
    value.color.float32[0] = 0.05f;
    value.color.float32[1] = 0.07f;
    value.color.float32[2] = 0.10f;
    value.color.float32[3] = 1.0f;
    return value;
}

} // namespace

bool Context::begin_frame(FrameTarget& out) {
    if (device_ == VK_NULL_HANDLE) {
        return false;
    }
    // A missing swapchain is a rebuild to make, not a reason to give up: `recreate_swapchain`
    // destroys the old one before it builds the new one, so a rebuild that failed while the
    // window was minimized (a minimized surface has no size) leaves none. A guard here returned
    // false before the rebuild below was ever reached, and the window never drew again.
    if (swapchain_ == VK_NULL_HANDLE) {
        rebuild_wanted_ = true;
    }
    if (vkWaitForFences(device_, 1, &in_flight_, VK_TRUE, UINT64_MAX) != VK_SUCCESS) {
        log_failure("vkWaitForFences");
        return false;
    }
    // The previous frame's timestamps are only readable once its fence has
    // signalled, which is exactly here. One frame in flight means one pending
    // pair, so this never races with the pair the frame below is about to write.
    read_gpu_time();
    // Before the acquire, never after: a signalled image_available_ that nothing
    // waits on would have to be reused, and a rebuild must not abandon one.
    if (rebuild_wanted_) {
        if (!recreate_swapchain()) {
            // Nothing to draw into: the window is minimized or its surface has no size yet. Wait a
            // moment and try again on the next frame rather than spinning on it.
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        return false;
    }

    uint32_t image_index = 0;
    // The desktop compositor can keep a swapchain's images while the window is minimized or
    // fully covered by another window. An acquire that waits for one forever is a window that
    // comes back frozen, with no event looked at: the wait is bounded, and a timeout is a frame
    // that is not drawn. The loop polls the window's events and asks again, so a window that
    // comes back to the front acquires its next image and carries on.
    constexpr uint64_t kAcquireTimeoutNs = 250'000'000ull;
    const VkResult acquired = vkAcquireNextImageKHR(
        device_, swapchain_, kAcquireTimeoutNs, image_available_, VK_NULL_HANDLE, &image_index);
    if (acquired == VK_TIMEOUT || acquired == VK_NOT_READY) {
        static bool told = false;
        if (!told) {
            told = true;
            std::fprintf(stderr,
                         "[v1] swapchain: no image in 250 ms (the window is minimized or "
                         "covered); the frame is skipped until one is free\n");
        }
        return false;  // the semaphore was not signalled: nothing waits on it
    }
    if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
        rebuild_wanted_ = true;  // the semaphore was not signalled: nothing waits on it
        return false;
    }
    if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) {
        log_failure("vkAcquireNextImageKHR");
        return false;
    }
    if (acquired == VK_SUBOPTIMAL_KHR) {
        rebuild_wanted_ = true;  // present this one, rebuild before the next
    }

    if (vkResetFences(device_, 1, &in_flight_) != VK_SUCCESS) {
        log_failure("vkResetFences");
        return false;
    }
    if (vkResetCommandBuffer(command_buffer_, 0) != VK_SUCCESS) {
        log_failure("vkResetCommandBuffer");
        return false;
    }

    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(command_buffer_, &begin) != VK_SUCCESS) {
        log_failure("vkBeginCommandBuffer");
        return false;
    }
    // Slot 0: the moment the GPU reaches this frame. Each render pass's end writes the next
    // slot (`record_gpu_pass`), so consecutive differences are the frame's GPU time and its
    // per-pass split.
    gpu_pass_names_.clear();
    gpu_query_count_ = 0;
    if (query_pool_ != VK_NULL_HANDLE) {
        vkCmdResetQueryPool(command_buffer_, query_pool_, 0, kGpuQuerySlots);
        vkCmdWriteTimestamp(command_buffer_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, query_pool_, 0);
        gpu_query_count_ = 1;
    }
    if (occlusion_pool_ != VK_NULL_HANDLE) {
        vkCmdResetQueryPool(command_buffer_, occlusion_pool_, 0, kOcclusionSlots);
        occlusion_slots_used_ = 0;
    }

    VkClearValue clears[2] = {clear_color(), VkClearValue{}};
    clears[1].depthStencil = {1.0f, 0};  // far plane, so nothing is occluded by nothing

    current_image_ = image_index;
    capture_ready_ = false;
    // The world draws into the scene target, not the image that is presented: the effect
    // chain has to read the frame it changes, and a presentable image cannot be sampled.
    VkRenderPassBeginInfo pass{};
    pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    pass.renderPass = scene_pass_;
    pass.framebuffer = scene_framebuffer_;
    pass.renderArea.extent = extent_;
    pass.clearValueCount = 2;
    pass.pClearValues = clears;
    vkCmdBeginRenderPass(command_buffer_, &pass, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport viewport{};
    viewport.width = static_cast<float>(extent_.width);
    viewport.height = static_cast<float>(extent_.height);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(command_buffer_, 0, 1, &viewport);
    VkRect2D scissor{};
    scissor.extent = extent_;
    vkCmdSetScissor(command_buffer_, 0, 1, &scissor);

    out.cmd = command_buffer_;
    out.image_index = current_image_;
    out.extent = extent_;
    out.delta_ms = last_frame_ms_;
    out.gpu_ms = last_frame_gpu_ms_;
    return true;
}

void Context::end_scene_pass(const char* name) {
    if (command_buffer_ != VK_NULL_HANDLE) {
        vkCmdEndRenderPass(command_buffer_);
        record_gpu_pass(name);
    }
}

void Context::begin_present_pass(const FrameTarget& frame) {
    if (command_buffer_ == VK_NULL_HANDLE || frame.image_index >= framebuffers_.size()) {
        return;
    }
    VkClearValue clears[2] = {clear_color(), VkClearValue{}};
    clears[1].depthStencil = {1.0f, 0};
    VkRenderPassBeginInfo pass{};
    pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    pass.renderPass = render_pass_;
    pass.framebuffer = framebuffers_[frame.image_index];
    pass.renderArea.extent = extent_;
    pass.clearValueCount = 2;
    pass.pClearValues = clears;
    vkCmdBeginRenderPass(command_buffer_, &pass, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport viewport{};
    viewport.width = static_cast<float>(extent_.width);
    viewport.height = static_cast<float>(extent_.height);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(command_buffer_, 0, 1, &viewport);
    VkRect2D scissor{};
    scissor.extent = extent_;
    vkCmdSetScissor(command_buffer_, 0, 1, &scissor);
}

bool Context::end_frame() {
    if (device_ == VK_NULL_HANDLE || command_buffer_ == VK_NULL_HANDLE) {
        return false;
    }
    vkCmdEndRenderPass(command_buffer_);
    record_gpu_pass("present");
    gpu_time_pending_ = query_pool_ != VK_NULL_HANDLE && gpu_query_count_ >= 2;
    occlusion_pending_ = occlusion_pool_ != VK_NULL_HANDLE && occlusion_slots_used_ > 0;
    occlusion_result_count_ = occlusion_slots_used_;
    // `--shot` copies here, after the timestamp so the capture is not in the frame's GPU time,
    // and before present so the image is still ours: `PRESENT_SRC` back after the copy.
    bool captured = false;
    if (capture_enabled_ && ensure_capture_buffer() && current_image_ < images_.size()) {
        VkImageMemoryBarrier to_transfer{};
        to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        to_transfer.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        to_transfer.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_transfer.image = images_[current_image_];
        to_transfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdPipelineBarrier(command_buffer_, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &to_transfer);

        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {extent_.width, extent_.height, 1};
        vkCmdCopyImageToBuffer(command_buffer_, images_[current_image_],
                               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, capture_buffer_, 1, &region);

        VkImageMemoryBarrier back = to_transfer;
        back.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        back.dstAccessMask = 0;
        back.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        back.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        vkCmdPipelineBarrier(command_buffer_, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &back);
        captured = true;
    }
    if (vkEndCommandBuffer(command_buffer_) != VK_SUCCESS) {
        log_failure("vkEndCommandBuffer");
        return false;
    }

    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    // This image's OWN present semaphore, not one shared by every image (`vk_context.hpp`): the
    // engine may still be waiting on the semaphore of a frame whose fence has already signalled.
    const VkSemaphore present_done =
        current_image_ < render_finished_.size() ? render_finished_[current_image_] : VK_NULL_HANDLE;
    if (present_done == VK_NULL_HANDLE) {
        log_failure("present semaphore for the acquired image");
        return false;
    }
    const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &image_available_;
    submit.pWaitDstStageMask = &wait_stage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &command_buffer_;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &present_done;
    if (vkQueueSubmit(queue_, 1, &submit, in_flight_) != VK_SUCCESS) {
        log_failure("vkQueueSubmit");
        return false;
    }

    VkPresentInfoKHR present{};
    present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &present_done;
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain_;
    present.pImageIndices = &current_image_;
    const VkResult presented = vkQueuePresentKHR(present_queue_, &present);
    if (presented == VK_ERROR_OUT_OF_DATE_KHR || presented == VK_SUBOPTIMAL_KHR) {
        rebuild_wanted_ = true;  // the next begin_frame rebuilds before it acquires
    } else if (presented != VK_SUCCESS) {
        log_failure("vkQueuePresentKHR");
        return false;
    }

    capture_ready_ = captured;
    const auto now = std::chrono::steady_clock::now();
    last_frame_ms_ = std::chrono::duration<double, std::milli>(now - last_frame_time_).count();
    last_frame_time_ = now;
    return true;
}

bool Context::ensure_capture_buffer() {
    if (capture_buffer_ != VK_NULL_HANDLE && capture_extent_.width == extent_.width &&
        capture_extent_.height == extent_.height) {
        return capture_mapped_ != nullptr;
    }
    if (capture_buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(allocator_, capture_buffer_, capture_allocation_);
        capture_buffer_ = VK_NULL_HANDLE;
        capture_allocation_ = VK_NULL_HANDLE;
        capture_mapped_ = nullptr;
    }
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(extent_.width) * extent_.height * 4u;
    VkBufferCreateInfo buffer{};
    buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer.size = bytes;
    buffer.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO;
    allocation.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT |
                       VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo info{};
    if (vmaCreateBuffer(allocator_, &buffer, &allocation, &capture_buffer_, &capture_allocation_,
                        &info) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: --shot could not allocate a %llu-byte read-back\n",
                     static_cast<unsigned long long>(bytes));
        capture_buffer_ = VK_NULL_HANDLE;
        capture_allocation_ = VK_NULL_HANDLE;
        capture_mapped_ = nullptr;
        capture_extent_ = {0, 0};
        return false;
    }
    capture_mapped_ = info.pMappedData;
    capture_extent_ = extent_;
    return capture_mapped_ != nullptr;
}

const uint8_t* Context::captured_frame(VkExtent2D& extent) {
    extent = capture_extent_;
    if (!capture_ready_ || capture_buffer_ == VK_NULL_HANDLE || capture_mapped_ == nullptr) {
        return nullptr;
    }
    vmaInvalidateAllocation(allocator_, capture_allocation_, 0, VK_WHOLE_SIZE);
    return static_cast<const uint8_t*>(capture_mapped_);
}

// Reads the pair written by the frame whose fence just signalled. WAIT_BIT is not
// needed and would stall on a driver that retired the fence slightly ahead of the
// writes; a failed read leaves the last value alone and is not fatal.
void Context::read_gpu_time() {
    if (query_pool_ == VK_NULL_HANDLE || !gpu_time_pending_) {
        return;
    }
    const uint32_t count = gpu_query_count_;
    uint64_t stamps[kGpuQuerySlots] = {};
    const VkResult result = vkGetQueryPoolResults(
        device_, query_pool_, 0, count, count * sizeof(uint64_t), stamps, sizeof(uint64_t),
        VK_QUERY_RESULT_64_BIT);
    if (result == VK_SUCCESS && count >= 2) {
        if (stamps[count - 1] > stamps[0]) {
            last_frame_gpu_ms_ =
                static_cast<double>(stamps[count - 1] - stamps[0]) * timestamp_period_ms_;
        }
        last_gpu_passes_.clear();
        // `gpu_pass_names_[i]` is the pass between stamps i and i+1.
        const uint32_t intervals = count - 1;
        for (uint32_t i = 0; i < intervals; ++i) {
            GpuPassTime pass;
            pass.name = i < gpu_pass_names_.size() ? gpu_pass_names_[i] : std::string("pass");
            pass.ms = stamps[i + 1] > stamps[i]
                          ? static_cast<double>(stamps[i + 1] - stamps[i]) * timestamp_period_ms_
                          : 0.0;
            last_gpu_passes_.push_back(pass);
        }
    }
    gpu_time_pending_ = false;
    // The occlusion pool's results for the frame whose fence just signalled: one
    // uint32 of samples per queried draw, in the order the device emitted them.
    if (occlusion_pool_ != VK_NULL_HANDLE && occlusion_pending_) {
        occlusion_results_.assign(occlusion_result_count_, 0);
        vkGetQueryPoolResults(device_, occlusion_pool_, 0, occlusion_result_count_,
                              occlusion_result_count_ * sizeof(uint32_t),
                              occlusion_results_.data(), sizeof(uint32_t), 0);
        occlusion_pending_ = false;
    }
}

} // namespace vk1
