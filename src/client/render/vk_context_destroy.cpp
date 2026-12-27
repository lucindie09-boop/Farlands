#include "src/client/render/vk_context.hpp"

// -----------------------------------------------------------------------------
// Context::destroy, bottom-up: the presenter thread first (it is joined before
// anything it could still be calling is torn down), then the frame's own
// objects, the query pools, the swapchain and scene targets, and last the
// device half -- pipeline cache, allocator, device, surface, messenger,
// instance. vkDestroy* accept VK_NULL_HANDLE, so a half-made create() needs no
// guards.
// -----------------------------------------------------------------------------

namespace vk1 {

void Context::destroy() {
    // The presenter thread is joined before anything it could still be calling is
    // torn down; queued-but-uncalled requests are dropped with it.
    presenter_.stop();
    const VkDevice device = device_.device();
    if (device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device);
        for (VkFence fence : in_flight_) vkDestroyFence(device, fence, nullptr);
        for (VkSemaphore semaphore : image_available_)
            vkDestroySemaphore(device, semaphore, nullptr);
        for (VkSemaphore semaphore : order_available_)
            vkDestroySemaphore(device, semaphore, nullptr);
        if (command_pool_ != VK_NULL_HANDLE) vkDestroyCommandPool(device, command_pool_, nullptr);
    }
    timing_.destroy(device);
    targets_.destroy();
    device_.destroy();

    for (VkFence& fence : in_flight_) fence = VK_NULL_HANDLE;
    for (VkSemaphore& semaphore : image_available_) semaphore = VK_NULL_HANDLE;
    for (VkSemaphore& semaphore : order_available_) semaphore = VK_NULL_HANDLE;
    last_submit_slot_ = -1;
    command_pool_ = VK_NULL_HANDLE;
    for (VkCommandBuffer& buffer : command_buffers_) buffer = VK_NULL_HANDLE;
    command_buffer_ = VK_NULL_HANDLE;
    next_slot_ = 0;
    active_slot_ = 0;
    current_image_ = 0;
    last_frame_ms_ = 0.0;
    device_lost_ = false;
}

} // namespace vk1
