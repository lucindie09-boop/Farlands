#include "src/client/render/vk_context.hpp"

#include <chrono>
#include <cstdio>
#include <thread>

// -----------------------------------------------------------------------------
// Context, part two: one frame, recorded, submitted and presented -- plus the
// frame's own objects (command pool and buffers, the per-slot acquire and
// ordering semaphores and fences).
//
// Two frames in flight, so the synchronisation is: wait THIS slot's fence
// (its last frame is two submissions back), acquire (this slot's
// image_available), record, submit (wait image_available, signal
// render_finished), present (wait render_finished). Same-queue submissions are
// implicitly ordered, so only host-written buffers need a slot of their own.
//
// The device, swapchain targets and GPU timing live in their own classes; this
// file reaches them through `device_`, `targets_` and `timing_`.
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

bool Context::create_frame_objects() {
    const VkDevice device = device_.device();
    const uint32_t graphics_family = device_.graphics_family();

    VkCommandPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool.queueFamilyIndex = graphics_family;
    if (vkCreateCommandPool(device, &pool, nullptr, &command_pool_) != VK_SUCCESS) {
        context_detail::log_failure("vkCreateCommandPool");
        return false;
    }

    VkCommandBufferAllocateInfo allocation{};
    allocation.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocation.commandPool = command_pool_;
    allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocation.commandBufferCount = context_detail::kFrameSlots;
    if (vkAllocateCommandBuffers(device, &allocation, command_buffers_) != VK_SUCCESS) {
        context_detail::log_failure("vkAllocateCommandBuffers");
        return false;
    }

    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    // One acquire semaphore a slot: each is waited on by exactly the submission that
    // acquired with it. The present semaphores are one a swapchain image and are made
    // with the swapchain (`ContextTargets::create_swapchain`), because their number follows the image count.
    for (VkSemaphore& available : image_available_) {
        if (vkCreateSemaphore(device, &semaphore, nullptr, &available) != VK_SUCCESS) {
            context_detail::log_failure("vkCreateSemaphore");
            return false;
        }
    }
    // The ordering semaphores the submit ping-pongs between frames (vk_context.hpp).
    for (VkSemaphore& order : order_available_) {
        if (vkCreateSemaphore(device, &semaphore, nullptr, &order) != VK_SUCCESS) {
            context_detail::log_failure("vkCreateSemaphore");
            return false;
        }
    }

    VkFenceCreateInfo fence{};
    fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;  // the first frames have nothing to wait for
    for (VkFence& in_flight : in_flight_) {
        if (vkCreateFence(device, &fence, nullptr, &in_flight) != VK_SUCCESS) {
            context_detail::log_failure("vkCreateFence");
            return false;
        }
    }
    return true;
}

namespace {

// The frame's CPU-blocked-on-GPU ledger (`frame_gpu_wait_ms_`): each wait the host
// pays for the device is timed here so the loop's CPU-work measure can leave it out.
inline double waited_ms(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(
               std::chrono::steady_clock::now() - start)
        .count();
}

} // namespace

bool Context::begin_frame(FrameTarget& out) {
    const VkDevice device = device_.device();
    if (device == VK_NULL_HANDLE) {
        return false;
    }
    // A missing swapchain is a rebuild to make, not a reason to give up: `ContextTargets::recreate`
    // destroys the old one before it builds the new one, so a rebuild that failed while the
    // window was minimized (a minimized surface has no size) leaves none. A guard here returned
    // false before the rebuild below was ever reached, and the window never drew again.
    if (targets_.swapchain() == VK_NULL_HANDLE) {
        targets_.set_rebuild_wanted(true);
    }
    // The present the previous end_frame posted lands its result here, one frame
    // late: OUT_OF_DATE/SUBOPTIMAL still become a rebuild before this frame's
    // acquire, exactly as the synchronous call used to set it.
    VkResult presented = VK_SUCCESS;
    if (presenter_.poll_result(presented)) {
        if (presented == VK_ERROR_OUT_OF_DATE_KHR || presented == VK_SUBOPTIMAL_KHR) {
            targets_.set_rebuild_wanted(true);
        } else if (presented != VK_SUCCESS) {
            return fail("vkQueuePresentKHR", presented);
        }
    }
    // The slot this frame records into. Its fence covers the frame two submissions
    // back, so waiting it is what makes every per-slot host write below safe.
    const uint32_t slot = next_slot_;
    // A null fence means an earlier submit failure could not recreate it; the
    // device is already marked lost and the run is on its way out, so there is
    // nothing to wait for.
    if (in_flight_[slot] != VK_NULL_HANDLE) {
        const auto fence_wait_start = std::chrono::steady_clock::now();
        const VkResult waited =
            vkWaitForFences(device, 1, &in_flight_[slot], VK_TRUE, UINT64_MAX);
        frame_gpu_wait_ms_ += waited_ms(fence_wait_start);
        if (waited != VK_SUCCESS) {
            return fail("vkWaitForFences", waited);
        }
    }
    // That slot's last frame's timestamps are only readable once its fence has
    // signalled, which is exactly here. Each slot has its own pending pair, so
    // this never races with the pair the other slot's frame is writing.
    timing_.read_slot(device, slot);
    // This slot is ours from here, win or lose: a failed acquire below leaves the
    // next begin_frame on the OTHER slot, whose own fence and results are intact.
    next_slot_ = (slot + 1) % context_detail::kFrameSlots;
    // Before the acquire, never after: a signalled image_available_ that nothing
    // waits on would have to be reused, and a rebuild must not abandon one.
    if (targets_.rebuild_wanted()) {
        if (!targets_.recreate()) {
            // Nothing to draw into: the window is minimized or its surface has no size yet. Wait a
            // moment and try again on the next frame rather than spinning on it.
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        return false;
    }

    // The desktop compositor can keep a swapchain's images while the window is minimized or
    // fully covered by another window. An acquire that waits for one forever is a window that
    // comes back frozen, with no event looked at. The wait must NOT sit inside the call
    // mutex, though: the presenter needs that mutex for vkQueuePresentKHR, and an acquire
    // parked on a queued present would hold it until the timeout while the present it waits
    // on cannot run -- the ~270 ms freezes. So each try is a non-blocking acquire under the
    // mutex, released before the retry sleep: the presenter slips in between attempts.
    constexpr auto kAcquireBudget = std::chrono::milliseconds(250);
    const auto acquire_deadline = std::chrono::steady_clock::now() + kAcquireBudget;
    const auto acquire_start = std::chrono::steady_clock::now();
    VkCommandBuffer slot_cmd = command_buffers_[slot];
    VkResult acquired = VK_NOT_READY;
    uint32_t image_index = 0;
    for (;;) {
        {
            // The swapchain object is externally synchronized against the presenter's
            // vkQueuePresentKHR, so the acquire takes the same call mutex -- briefly.
            std::lock_guard<std::mutex> call(presenter_.call_mutex);
            acquired = vkAcquireNextImageKHR(device, targets_.swapchain(), 0,
                                           image_available_[slot], VK_NULL_HANDLE,
                                           &image_index);
        }
        if (acquired != VK_NOT_READY && acquired != VK_TIMEOUT) {
            break;
        }
        if (std::chrono::steady_clock::now() >= acquire_deadline) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
    // However long the acquire took is however long the host waited on the
    // present/GPU side; a fast acquire adds ~0.
    frame_gpu_wait_ms_ += waited_ms(acquire_start);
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
        targets_.set_rebuild_wanted(true);  // the semaphore was not signalled: nothing waits on it
        return false;
    }
    if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) {
        return fail("vkAcquireNextImageKHR", acquired);
    }
    if (acquired == VK_SUBOPTIMAL_KHR) {
        targets_.set_rebuild_wanted(true);  // present this one, rebuild before the next
    }

    // The fence is NOT reset here: it stays signaled from begin_frame's wait until
    // end_frame resets it immediately before the submit that needs it unsignaled.
    // A frame that dies between the two (a failed end or a rejected submit) then
    // leaves the fence signaled, and the slot's next wait returns instead of
    // hanging the run on a fence nothing will ever signal.
    const VkResult reset = vkResetCommandBuffer(slot_cmd, 0);
    if (reset != VK_SUCCESS) {
        reset_acquire_semaphore(slot);
        return fail("vkResetCommandBuffer", reset);
    }

    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    const VkResult began = vkBeginCommandBuffer(slot_cmd, &begin);
    if (began != VK_SUCCESS) {
        reset_acquire_semaphore(slot);
        return fail("vkBeginCommandBuffer", began);
    }
    command_buffer_ = slot_cmd;
    active_slot_ = slot;
    // Slot's queries: this slot's range of each pool. Each render pass's end writes the
    // next slot (`record_gpu_pass`), so consecutive differences are the frame's GPU
    // time and its per-pass split.
    timing_.begin_slot(slot_cmd, slot);

    VkClearValue clears[2] = {clear_color(), VkClearValue{}};
    clears[1].depthStencil = {1.0f, 0};  // far plane, so nothing is occluded by nothing

    current_image_ = image_index;
    targets_.note_capture_ready(false);
    const VkExtent2D extent = targets_.extent();
    // The world draws into the scene target, not the image that is presented: the effect
    // chain has to read the frame it changes, and a presentable image cannot be sampled.
    VkRenderPassBeginInfo pass{};
    pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    pass.renderPass = targets_.scene_pass();
    pass.framebuffer = targets_.scene_framebuffer();
    pass.renderArea.extent = extent;
    pass.clearValueCount = 2;
    pass.pClearValues = clears;
    vkCmdBeginRenderPass(command_buffer_, &pass, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport viewport{};
    viewport.width = static_cast<float>(extent.width);
    viewport.height = static_cast<float>(extent.height);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(command_buffer_, 0, 1, &viewport);
    VkRect2D scissor{};
    scissor.extent = extent;
    vkCmdSetScissor(command_buffer_, 0, 1, &scissor);

    out.cmd = command_buffer_;
    out.image_index = current_image_;
    out.slot = slot;
    out.extent = extent;
    out.delta_ms = last_frame_ms_;
    out.gpu_ms = timing_.last_gpu_ms();
    return true;
}

void Context::end_scene_pass(const char* name) {
    if (command_buffer_ != VK_NULL_HANDLE) {
        vkCmdEndRenderPass(command_buffer_);
        record_gpu_pass(name);
    }
}

void Context::begin_present_pass(const FrameTarget& frame) {
    if (command_buffer_ == VK_NULL_HANDLE ||
        frame.image_index >= targets_.present_framebuffer_count()) {
        return;
    }
    VkClearValue clears[2] = {clear_color(), VkClearValue{}};
    clears[1].depthStencil = {1.0f, 0};
    VkRenderPassBeginInfo pass{};
    pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    pass.renderPass = targets_.render_pass();
    pass.framebuffer = targets_.present_framebuffer(frame.image_index);
    pass.renderArea.extent = targets_.extent();
    pass.clearValueCount = 2;
    pass.pClearValues = clears;
    vkCmdBeginRenderPass(command_buffer_, &pass, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport viewport{};
    const VkExtent2D extent = targets_.extent();
    viewport.width = static_cast<float>(extent.width);
    viewport.height = static_cast<float>(extent.height);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(command_buffer_, 0, 1, &viewport);
    VkRect2D scissor{};
    scissor.extent = extent;
    vkCmdSetScissor(command_buffer_, 0, 1, &scissor);
}

bool Context::end_frame() {
    const VkDevice device = device_.device();
    if (device == VK_NULL_HANDLE || command_buffer_ == VK_NULL_HANDLE) {
        return false;
    }
    vkCmdEndRenderPass(command_buffer_);
    record_gpu_pass("present");
    const uint32_t slot = active_slot_;
    timing_.end_slot(slot);
    // `--shot` copies here, after the timestamp so the capture is not in the frame's GPU time,
    // and before present so the image is still ours: `PRESENT_SRC` back after the copy.
    const bool captured = targets_.record_capture_copy(command_buffer_, current_image_);
    const VkResult ended = vkEndCommandBuffer(command_buffer_);
    if (ended != VK_SUCCESS) {
        reset_acquire_semaphore(slot);
        return fail("vkEndCommandBuffer", ended);
    }

    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    // This image's OWN present semaphore, not one shared by every image (`vk_context.hpp`): the
    // engine may still be waiting on the semaphore of a frame whose fence has already signalled.
    const VkSemaphore present_done = targets_.present_semaphore(current_image_);
    if (present_done == VK_NULL_HANDLE) {
        reset_acquire_semaphore(slot);
        context_detail::log_failure("present semaphore for the acquired image");
        return false;
    }
    // Up to two waits: this image's acquire semaphore, and -- once a frame has
    // been submitted -- the ordering semaphore the previous submit signalled.
    // The second makes the queue-order dependency on the previous frame's
    // shared-target writes explicit (vk_context.hpp); on a single queue the
    // executions were already serial, so it costs nothing.
    VkSemaphore waits[2] = {image_available_[slot], VK_NULL_HANDLE};
    VkPipelineStageFlags wait_stages[2] = {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                           VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT};
    VkSemaphore signals[2] = {present_done, order_available_[slot]};
    uint32_t wait_count = 1;
    if (last_submit_slot_ >= 0) {
        waits[1] = order_available_[last_submit_slot_];
        wait_count = 2;
    }
    submit.waitSemaphoreCount = wait_count;
    submit.pWaitSemaphores = waits;
    submit.pWaitDstStageMask = wait_stages;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &command_buffer_;
    submit.signalSemaphoreCount = 2;
    submit.pSignalSemaphores = signals;
    // The fence goes unsignaled here, not in begin_frame: every early return
    // above then leaves it signaled from the slot's last completed frame, so a
    // frame that dies mid-record cannot hang the slot's next wait. Only the
    // submit below needs it unsignaled.
    if (in_flight_[slot] != VK_NULL_HANDLE) {
        const VkResult reset = vkResetFences(device, 1, &in_flight_[slot]);
        if (reset != VK_SUCCESS) {
            reset_acquire_semaphore(slot);
            return fail("vkResetFences", reset);
        }
    }
    const VkResult submitted = this->submit(submit, in_flight_[slot]);
    if (submitted != VK_SUCCESS) {
        reset_acquire_semaphore(slot);
        // The fence was reset and nothing will signal it: left unsignaled it
        // would hang this slot's next begin_frame forever. Recreate it signaled,
        // the state creation left it in; a device too sick for even that is
        // marked lost so the run exits instead of waiting on it.
        if (in_flight_[slot] != VK_NULL_HANDLE) {
            vkDestroyFence(device, in_flight_[slot], nullptr);
            in_flight_[slot] = VK_NULL_HANDLE;
            VkFenceCreateInfo fence{};
            fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
            fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            if (vkCreateFence(device, &fence, nullptr, &in_flight_[slot]) != VK_SUCCESS) {
                context_detail::log_failure("vkCreateFence");
                device_lost_ = true;
            }
        }
        return fail("vkQueueSubmit", submitted);
    }
    last_submit_slot_ = slot;

    // The present itself runs on the presenter's thread; its VkResult is picked
    // up by the next begin_frame. `post` blocks only if the presenter falls
    // kMaxPending requests behind, which is the backpressure the per-slot
    // semaphores need -- GPU/present bound, so it joins the wait ledger.
    const auto post_start = std::chrono::steady_clock::now();
    presenter_.post(targets_.swapchain(), present_done, current_image_);
    frame_gpu_wait_ms_ += waited_ms(post_start);

    targets_.note_capture_ready(captured);
    const auto now = std::chrono::steady_clock::now();
    last_frame_ms_ = std::chrono::duration<double, std::milli>(now - last_frame_time_).count();
    last_frame_time_ = now;
    return true;
}

} // namespace vk1
