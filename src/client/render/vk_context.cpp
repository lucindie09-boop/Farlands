#include "src/client/render/vk_context.hpp"

// The window seam comes second: it names the instance extensions the surface needs
// and creates the surface, so this file builds the instance around them without
// knowing which library made the window.
#include "src/client/platform/vk_window.hpp"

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

void Context::wait_frame() {
    if (device_.device() != VK_NULL_HANDLE) {
        // Both slots: a rebuild may touch what either in-flight frame still reads.
        vkWaitForFences(device_.device(), context_detail::kFrameSlots, in_flight_, VK_TRUE,
                       UINT64_MAX);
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
