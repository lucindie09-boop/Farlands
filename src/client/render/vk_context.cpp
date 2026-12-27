#include "src/client/render/vk_context.hpp"

// The window seam comes second: it names the instance extensions the surface needs
// and creates the surface, so this file builds the instance around them without
// knowing which library made the window.
#include "src/client/base/vk_window.hpp"

#include <chrono>
#include <cstdio>

// -----------------------------------------------------------------------------
// Context, part one: `create`/`destroy` orchestrate the three parts that own the
// state -- ContextDevice (vk_context_device.cpp), ContextTargets
// (vk_context_targets.cpp, vk_context_scene.cpp, vk_context_readback.cpp) and
// ContextTiming (vk_context_timing.cpp) -- and the frame's own synchronisation
// lives in vk_context_frame.cpp and vk_context_destroy.cpp.
//
// Failure is a message and a false, never an abort: a machine with no Vulkan
// driver should say so and exit, not crash the window it just opened.
// -----------------------------------------------------------------------------

namespace vk1 {

bool Context::create(Window* window, uint32_t width, uint32_t height) {
    uint32_t required_count = 0;
    const char* const* required = window != nullptr ? window->instance_extensions(required_count) : nullptr;
    if (required == nullptr || required_count == 0) {
        std::fprintf(stderr, "vulkan_v1: the window could not name the Vulkan instance extensions\n");
        return false;
    }
    if (!device_.create_instance(required, required_count)) {
        return false;
    }
    if (!device_.create_surface(window)) {
        return false;
    }
    targets_.set_pending_size(width, height);
    if (!device_.pick_device() || !device_.create_device() || !device_.create_allocator()) {
        return false;
    }
    if (!device_.create_pipeline_cache() || !targets_.create_swapchain()
        || !targets_.create_depth_resources() || !targets_.create_render_pass()
        || !targets_.create_framebuffers() || !targets_.create_scene_resources()
        || !create_frame_objects()
        || !timing_.create_pools(device_.device(), device_.physical_device())) {
        return false;
    }
    if (device_.validation_strict() && device_.debug_messenger() == VK_NULL_HANDLE) {
        // Strict asked for the layer and got none -- no SDK layer installed, or a build with
        // validation compiled out. The error count stays zero in that case whether or not anything
        // is wrong, so a CI leg has to be told not to read it as a pass.
        device_.flag_validation_unavailable();
    }
    presenter_.start(device_.present_queue());  // presents run on their own thread from here
    last_frame_time_ = std::chrono::steady_clock::now();
    return true;
}

bool Context::fail(const char* what, VkResult result) {
    if (result == VK_ERROR_DEVICE_LOST && !device_lost_) {
        device_lost_ = true;
        std::fprintf(stderr, "vulkan_v1: the graphics device was lost (%s)\n", what);
    } else {
        context_detail::log_failure(what);
    }
    return false;
}

void Context::reset_acquire_semaphore(uint32_t slot) {
    const VkDevice device = device_.device();
    if (device == VK_NULL_HANDLE || slot >= context_detail::kFrameSlots ||
        image_available_[slot] == VK_NULL_HANDLE) {
        return;
    }
    // Create the replacement first: a device too sick to make a semaphore keeps
    // the old one, which is no worse off than before the call.
    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    VkSemaphore fresh = VK_NULL_HANDLE;
    if (vkCreateSemaphore(device, &semaphore, nullptr, &fresh) == VK_SUCCESS &&
        fresh != VK_NULL_HANDLE) {
        vkDestroySemaphore(device, image_available_[slot], nullptr);
        image_available_[slot] = fresh;
    }
}

void Context::wait_frame() {
    if (device_.device() == VK_NULL_HANDLE) {
        return;
    }
    // Both slots: a rebuild may touch what either in-flight frame still reads.
    // The result is not ignored: a lost device answers DEVICE_LOST here too.
    // A null fence is one a failed submit could not recreate; it has nothing
    // in flight, so it is left out rather than waited on.
    VkFence pending[context_detail::kFrameSlots];
    uint32_t count = 0;
    for (VkFence fence : in_flight_) {
        if (fence != VK_NULL_HANDLE) {
            pending[count++] = fence;
        }
    }
    if (count == 0) {
        return;
    }
    const VkResult waited =
        vkWaitForFences(device_.device(), count, pending, VK_TRUE, UINT64_MAX);
    if (waited != VK_SUCCESS) {
        fail("vkWaitForFences", waited);
    }
}

void Context::record_gpu_pass(const std::string& name) {
    timing_.record_pass(command_buffer_, active_slot_, name);
}

bool Context::set_sample_count(uint32_t samples) {
    return targets_.set_sample_count(samples);
}

void Context::record_frame_tile(VkCommandBuffer cmd) {
    targets_.record_frame_tile(cmd, active_slot_);
}

bool Context::take_frame_tile(FrameTile& tile) {
    return targets_.take_frame_tile(tile, active_slot_);
}

} // namespace vk1
