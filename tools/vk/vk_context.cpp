#include "tools/vk/vk_context.hpp"

// The window seam comes second: it names the instance extensions the surface needs
// and creates the surface, so this file builds the instance around them without
// knowing which library made the window.
#include "tools/vk/vk_window.hpp"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <vector>

// -----------------------------------------------------------------------------
// V1's context, part one: the objects that live as long as the window does —
// instance, surface, device, command pool, synchronisation — and their teardown.
//
// The swapchain half is vk_context_swapchain.cpp (sizes and framebuffers change
// with the window) and the record/submit half is vk_context_frame.cpp.
//
// The order here is the only order that works: the surface needs an instance made
// with the extensions the window asks for, the device needs the surface (it picks
// the present queue), and the swapchain needs both.
//
// Failure is a message and a false, never an abort: a machine with no Vulkan
// driver should say so and exit, not crash the window it just opened.
// -----------------------------------------------------------------------------

namespace vk1 {

namespace {

constexpr const char* kValidationLayer = "VK_LAYER_KHRONOS_validation";

// The layer's ERROR messages, counted rather than merely printed. A warning is a smell; an error is
// a mistake the spec names. `--validate-strict` turns a non-zero count into a failing exit code, so
// a CI step or a script can fail on the layer rather than on someone reading a log.
std::atomic<int32_t> g_validation_errors{0};
// Set when a strict run asked for the layer and did not get one. Zero errors then means "nothing was
// checked", not "nothing was wrong".
std::atomic<bool> g_validation_unavailable{false};

VKAPI_ATTR VkBool32 VKAPI_CALL on_validation(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                             VkDebugUtilsMessageTypeFlagsEXT,
                                             const VkDebugUtilsMessengerCallbackDataEXT* data,
                                             void*) {
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        g_validation_errors.fetch_add(1, std::memory_order_relaxed);
    }
    if (severity < VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        return VK_FALSE;
    }
    std::fprintf(stderr, "vulkan_v1 validation: %s\n",
                 data->pMessage != nullptr ? data->pMessage : "");
    return VK_FALSE;
}

} // namespace

int32_t validation_error_count() { return g_validation_errors.load(std::memory_order_relaxed); }

bool validation_layer_present() {
    return !g_validation_unavailable.load(std::memory_order_relaxed);
}

void Context::log_failure(const char* what) const {
    std::fprintf(stderr, "vulkan_v1: %s failed\n", what);
}

bool Context::create(Window* window, uint32_t width, uint32_t height) {
    uint32_t required_count = 0;
    const char* const* required = window != nullptr ? window->instance_extensions(required_count) : nullptr;
    if (required == nullptr || required_count == 0) {
        std::fprintf(stderr, "vulkan_v1: the window could not name the Vulkan instance extensions\n");
        return false;
    }
    if (!create_instance(required, required_count)) {
        return false;
    }
    if (window->create_surface(instance_, &surface_) != VK_SUCCESS
        || surface_ == VK_NULL_HANDLE) {
        std::fprintf(stderr, "vulkan_v1: could not create the window surface\n");
        return false;
    }
    pending_width_ = width;
    pending_height_ = height;
    if (!pick_device() || !create_device()) {
        return false;
    }
    if (!create_allocator(instance_, physical_device_, device_, allocator_)) {
        return false;
    }
    if (!create_pipeline_cache() || !create_swapchain() || !create_depth_resources()
        || !create_render_pass() || !create_framebuffers() || !create_scene_resources()
        || !create_frame_objects() || !create_query_pool()) {
        return false;
    }
    if (validation_strict_ && debug_messenger_ == VK_NULL_HANDLE) {
        // Strict asked for the layer and got none -- no SDK layer installed, or a build with
        // validation compiled out. The error count stays zero in that case whether or not anything
        // is wrong, so a CI leg has to be told not to read it as a pass.
        g_validation_unavailable.store(true, std::memory_order_relaxed);
    }
    last_frame_time_ = std::chrono::steady_clock::now();
    return true;
}

bool Context::create_instance(const char* const* required, uint32_t required_count) {
    std::vector<const char*> extensions(required, required + required_count);

    const auto try_create = [&](bool with_validation) -> bool {
        VkApplicationInfo app{};
        app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        app.pApplicationName = "vulkan_v1";
        app.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
        app.pEngineName = "farlands";
        app.engineVersion = VK_MAKE_VERSION(0, 1, 0);
        // 1.2 rather than 1.1: the indirect draw path indexes an array of slab
        // storage buffers by draw id, which needs the descriptor-indexing
        // features that only exist from 1.2 on.
        app.apiVersion = VK_API_VERSION_1_2;

        VkInstanceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        info.pApplicationInfo = &app;
        // Synchronization validation: the layer traces the semaphore and barrier graph and names a
        // mistake the spec calls out -- a present-wait semaphore still in use, a missing barrier
        // between an upload and its draw -- as an ERROR, which is exactly what the count above can
        // fail a run on. Only in strict mode, because it is the layer's slowest feature.
        const VkValidationFeatureEnableEXT sync_feature =
            VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
        VkValidationFeaturesEXT validation_features{};
        validation_features.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
        if (with_validation && validation_strict_) {
            validation_features.enabledValidationFeatureCount = 1;
            validation_features.pEnabledValidationFeatures = &sync_feature;
            info.pNext = &validation_features;
        }
        info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
        info.ppEnabledExtensionNames = extensions.data();
        if (with_validation) {
            info.enabledLayerCount = 1;
            info.ppEnabledLayerNames = &kValidationLayer;
        }
        return vkCreateInstance(&info, nullptr, &instance_) == VK_SUCCESS;
    };

    // Validation is compiled in both build kinds (`NDEBUG` is what `scons v1` sets). Only the
    // default differs, and it lives in `validation_enabled_` (`vk_context.hpp`): a measurement
    // run in a release build stays without the layer unless `--validate-strict` asks for it.
    // With the extension out of the list, `try_create(false)` is the path below and no messenger
    // is made either.
    if (validation_enabled_) {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        if (try_create(true)) {
            return create_debug_messenger();
        }
        // The LOADER can be present without the validation layer installed.
        std::fprintf(stderr, "vulkan_v1: no validation layer available, continuing without it\n");
        instance_ = VK_NULL_HANDLE;
        extensions.pop_back();
    }
    if (try_create(false)) {
        return true;
    }
    log_failure("vkCreateInstance");
    return false;
}

bool Context::create_debug_messenger() {
    auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
        vkGetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT"));
    if (create == nullptr) {
        return true;  // the extension was not really there; not fatal
    }
    VkDebugUtilsMessengerCreateInfoEXT info{};
    info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT
                         | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT
                     | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT
                     | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    // The same feature the instance asked for, chained here as well: this is the messenger that
    // stays for the run, and instance-creation itself is only covered while the features struct is
    // reachable from these create infos.
    const VkValidationFeatureEnableEXT sync_feature =
        VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
    VkValidationFeaturesEXT validation_features{};
    validation_features.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
    if (validation_strict_) {
        validation_features.enabledValidationFeatureCount = 1;
        validation_features.pEnabledValidationFeatures = &sync_feature;
        info.pNext = &validation_features;
    }
    info.pfnUserCallback = on_validation;
    return create(instance_, &info, nullptr, &debug_messenger_) == VK_SUCCESS;
}

bool Context::pick_device() {
    uint32_t count = 0;
    if (vkEnumeratePhysicalDevices(instance_, &count, nullptr) != VK_SUCCESS || count == 0) {
        std::fprintf(stderr, "vulkan_v1: no Vulkan device on this machine\n");
        return false;
    }
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance_, &count, devices.data());

    int best_score = -1;
    for (VkPhysicalDevice device : devices) {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(device, &properties);

        uint32_t family_count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(device, &family_count, nullptr);
        std::vector<VkQueueFamilyProperties> families(family_count);
        vkGetPhysicalDeviceQueueFamilyProperties(device, &family_count, families.data());

        uint32_t graphics = ~0u;
        uint32_t present = ~0u;
        for (uint32_t i = 0; i < family_count; ++i) {
            if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0) {
                continue;
            }
            VkBool32 supports_present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(device, i, surface_, &supports_present);
            if (graphics == ~0u) {
                graphics = i;
            }
            if (supports_present == VK_TRUE) {
                present = i;
                break;
            }
        }
        if (graphics == ~0u || present == ~0u) {
            continue;
        }

        // The swapchain extension is not optional here, and a device can lack it.
        uint32_t extension_count = 0;
        vkEnumerateDeviceExtensionProperties(device, nullptr, &extension_count, nullptr);
        std::vector<VkExtensionProperties> available(extension_count);
        vkEnumerateDeviceExtensionProperties(device, nullptr, &extension_count, available.data());
        bool has_swapchain = false, has_memory_budget = false;
        // The indirect draw path indexes a fixed array of slab storage buffers
        // by draw id, which is a 1.2 feature set; a device without it has no
        // fallback, so it is not usable.
        const bool has_vulkan_1_2 = properties.apiVersion >= VK_MAKE_API_VERSION(0, 0, 1, 2);
        for (const VkExtensionProperties& extension : available) {
            if (std::strcmp(extension.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) {
                has_swapchain = true;
            }
            if (std::strcmp(extension.extensionName, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME) == 0) has_memory_budget = true;
        }
        if (!has_swapchain || !has_vulkan_1_2) {
            continue;
        }

        // Discrete first: V1 is a correctness check, but a software rasteriser
        // would make the core look slow for no reason.
        const int score = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3
                        : properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                        : properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU ? 1
                        : 0;
        if (score > best_score) {
            best_score = score;
            physical_device_ = device;
            graphics_family_ = graphics;
            present_family_ = present;
            memory_budget_ = has_memory_budget;
        }
    }
    if (physical_device_ == VK_NULL_HANDLE) {
        std::fprintf(stderr, "vulkan_v1: no device with graphics, present and a swapchain\n");
        return false;
    }
    return true;
}

bool Context::create_device() {
    const float priority = 1.0f;
    std::vector<uint32_t> families{graphics_family_};
    if (present_family_ != graphics_family_) {
        families.push_back(present_family_);
    }
    std::vector<VkDeviceQueueCreateInfo> queues;
    for (uint32_t family : families) {
        VkDeviceQueueCreateInfo queue{};
        queue.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        queue.queueFamilyIndex = family;
        queue.queueCount = 1;
        queue.pQueuePriorities = &priority;
        queues.push_back(queue);
    }

    const char* extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME};
    VkPhysicalDeviceFeatures features{};
    // `multiDrawIndirect` lets one vkCmdDrawIndirect carry more than one command;
    // it is a plain VkPhysicalDeviceFeatures bit. `shaderDrawParameters` -- the
    // DrawIndex built-in the params SSBO is indexed by -- is a 1.1 feature and
    // lives in its own struct, chained below.
    features.multiDrawIndirect = VK_TRUE;
    // Out-of-range descriptor-array reads return zero rather than faulting: the
    // slab array has spare slots, and this is the cheap insurance for them.
    features.robustBufferAccess = VK_TRUE;
    // Dynamic indexing of a storage-buffer array is a base feature bit.
    features.shaderStorageBufferArrayDynamicIndexing = VK_TRUE;
    // The non-uniform half -- the shader's slab id comes out of a buffer, so it
    // is not dynamically uniform -- is a descriptor-indexing feature.
    VkPhysicalDeviceDescriptorIndexingFeatures descriptor_indexing{};
    descriptor_indexing.sType =
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES;
    descriptor_indexing.shaderStorageBufferArrayNonUniformIndexing = VK_TRUE;
    VkPhysicalDeviceVulkan11Features vulkan11{};
    vulkan11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
    vulkan11.shaderDrawParameters = VK_TRUE;
    descriptor_indexing.pNext = &vulkan11;

    VkDeviceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    info.pNext = &descriptor_indexing;
    info.queueCreateInfoCount = static_cast<uint32_t>(queues.size());
    info.pQueueCreateInfos = queues.data();
    info.enabledExtensionCount = memory_budget_ ? 2u : 1u;
    info.ppEnabledExtensionNames = extensions;
    info.pEnabledFeatures = &features;
    if (vkCreateDevice(physical_device_, &info, nullptr, &device_) != VK_SUCCESS) {
        log_failure("vkCreateDevice");
        return false;
    }
    vkGetDeviceQueue(device_, graphics_family_, 0, &queue_);
    vkGetDeviceQueue(device_, present_family_, 0, &present_queue_);
    return true;
}

bool Context::create_frame_objects() {
    VkCommandPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool.queueFamilyIndex = graphics_family_;
    if (vkCreateCommandPool(device_, &pool, nullptr, &command_pool_) != VK_SUCCESS) {
        log_failure("vkCreateCommandPool");
        return false;
    }

    VkCommandBufferAllocateInfo allocation{};
    allocation.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocation.commandPool = command_pool_;
    allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocation.commandBufferCount = kFrameSlots;
    if (vkAllocateCommandBuffers(device_, &allocation, command_buffers_) != VK_SUCCESS) {
        log_failure("vkAllocateCommandBuffers");
        return false;
    }

    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    // One acquire semaphore a slot: each is waited on by exactly the submission that
    // acquired with it. The present semaphores are one a swapchain image and are made
    // with the swapchain (`create_swapchain`), because their number follows the image count.
    for (VkSemaphore& available : image_available_) {
        if (vkCreateSemaphore(device_, &semaphore, nullptr, &available) != VK_SUCCESS) {
            log_failure("vkCreateSemaphore");
            return false;
        }
    }
    // The ordering semaphores the submit ping-pongs between frames (vk_context.hpp).
    for (VkSemaphore& order : order_available_) {
        if (vkCreateSemaphore(device_, &semaphore, nullptr, &order) != VK_SUCCESS) {
            log_failure("vkCreateSemaphore");
            return false;
        }
    }

    VkFenceCreateInfo fence{};
    fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;  // the first frames have nothing to wait for
    for (VkFence& in_flight : in_flight_) {
        if (vkCreateFence(device_, &fence, nullptr, &in_flight) != VK_SUCCESS) {
            log_failure("vkCreateFence");
            return false;
        }
    }
    return true;
}

void Context::wait_frame() {
    if (device_ != VK_NULL_HANDLE) {
        // Both slots: a rebuild may touch what either in-flight frame still reads.
        vkWaitForFences(device_, kFrameSlots, in_flight_, VK_TRUE, UINT64_MAX);
    }
}

// One slot per render pass plus the frame's start timestamp. A device without timestamp
// support is not an error: the driver then reports wall time only, which is still enough to
// see whether --novsync moved anything.
std::string Context::device_description() const {
    if (physical_device_ == VK_NULL_HANDLE) {
        return "no device";
    }
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical_device_, &properties);
    // driverVersion packs vendor-specific bits; print it raw alongside the name.
    char text[256];
    std::snprintf(text, sizeof(text), "%s (api %u.%u.%u, driver %u)", properties.deviceName,
                  VK_API_VERSION_MAJOR(properties.apiVersion),
                  VK_API_VERSION_MINOR(properties.apiVersion),
                  VK_API_VERSION_PATCH(properties.apiVersion), properties.driverVersion);
    return text;
}

bool Context::create_query_pool() {
    if (device_ == VK_NULL_HANDLE || physical_device_ == VK_NULL_HANDLE) {
        return true;
    }
    if (occlusion_probe_) {
        VkQueryPoolCreateInfo occlusion{};
        occlusion.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        occlusion.queryType = VK_QUERY_TYPE_OCCLUSION;
        occlusion.queryCount = kOcclusionSlots * kFrameSlots;
        if (vkCreateQueryPool(device_, &occlusion, nullptr, &occlusion_pool_)
            != VK_SUCCESS) {
            occlusion_pool_ = VK_NULL_HANDLE;
            log_failure("vkCreateQueryPool (occlusion)");
        }
    }
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical_device_, &properties);
    if (properties.limits.timestampComputeAndGraphics == VK_FALSE
        || properties.limits.timestampPeriod == 0.0f) {
        std::fprintf(stderr, "vulkan_v1: no GPU timestamps on this device; reporting wall time only\n");
        return true;
    }
    VkQueryPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = kGpuQuerySlots * kFrameSlots;
    if (vkCreateQueryPool(device_, &info, nullptr, &query_pool_) != VK_SUCCESS) {
        query_pool_ = VK_NULL_HANDLE;
        log_failure("vkCreateQueryPool");
        return true;  // timing is a report, not a reason to have no window
    }
    // timestampPeriod is nanoseconds per tick.
    timestamp_period_ms_ = static_cast<double>(properties.limits.timestampPeriod) / 1.0e6;
    return true;
}

void Context::destroy() {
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
