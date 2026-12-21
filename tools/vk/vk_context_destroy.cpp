#include "tools/vk/vk_context.hpp"

namespace vk1 {

void Context::destroy() {
    // The presenter thread is joined before anything it could still be calling is
    // torn down; queued-but-uncalled requests are dropped with it.
    presenter_.stop();
    if (device_ != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device_);
        // vkDestroy* accept VK_NULL_HANDLE, so a half-made create() needs no guards.
        for (VkFence fence : in_flight_) vkDestroyFence(device_, fence, nullptr);
        for (VkSemaphore semaphore : image_available_)
            vkDestroySemaphore(device_, semaphore, nullptr);
        for (VkSemaphore semaphore : order_available_)
            vkDestroySemaphore(device_, semaphore, nullptr);
        if (command_pool_ != VK_NULL_HANDLE) vkDestroyCommandPool(device_, command_pool_, nullptr);
        if (query_pool_ != VK_NULL_HANDLE) vkDestroyQueryPool(device_, query_pool_, nullptr);
        if (occlusion_pool_ != VK_NULL_HANDLE) vkDestroyQueryPool(device_, occlusion_pool_, nullptr);
        destroy_swapchain_views();
        destroy_scene_resources();
        destroy_pipeline_cache();
        if (render_pass_ != VK_NULL_HANDLE) vkDestroyRenderPass(device_, render_pass_, nullptr);
        // After every buffer and image taken from it, before the device it belongs
        // to. VMA reports anything still allocated at this point.
        destroy_allocator(allocator_);
        vkDestroyDevice(device_, nullptr);
    }
    for (VkFence& fence : in_flight_) fence = VK_NULL_HANDLE;
    for (VkSemaphore& semaphore : image_available_) semaphore = VK_NULL_HANDLE;
    for (VkSemaphore& semaphore : order_available_) semaphore = VK_NULL_HANDLE;
    last_submit_slot_ = -1;
    command_pool_ = VK_NULL_HANDLE;
    for (VkCommandBuffer& buffer : command_buffers_) buffer = VK_NULL_HANDLE;
    query_pool_ = VK_NULL_HANDLE;
    occlusion_pool_ = VK_NULL_HANDLE;
    command_buffer_ = VK_NULL_HANDLE;
    render_pass_ = VK_NULL_HANDLE;
    device_ = VK_NULL_HANDLE;
    physical_device_ = VK_NULL_HANDLE;

    if (surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(instance_, surface_, nullptr);
    }
    surface_ = VK_NULL_HANDLE;
    // Not inside `#ifndef NDEBUG`: the messenger exists whenever the layer was actually loaded,
    // which `--validate-strict` asks for even in a build that leaves the layer off by default.
    if (debug_messenger_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
        auto destroy_messenger = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroy_messenger != nullptr) {
            destroy_messenger(instance_, debug_messenger_, nullptr);
        }
    }
    debug_messenger_ = VK_NULL_HANDLE;
    if (instance_ != VK_NULL_HANDLE) {
        vkDestroyInstance(instance_, nullptr);
    }
    instance_ = VK_NULL_HANDLE;
}

} // namespace vk1
