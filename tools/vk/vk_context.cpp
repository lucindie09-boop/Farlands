#include "tools/vk/vk_context.hpp"

// GLFW comes second and with its Vulkan half switched on: vk_context.hpp already
// includes <vulkan/vulkan.h>, and GLFW_INCLUDE_VULKAN is what makes glfw3.h
// declare glfwCreateWindowSurface at all.
#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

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
// with GLFW's required extensions, the device needs the surface (it picks the
// present queue), and the swapchain needs both.
//
// Failure is a message and a false, never an abort: a machine with no Vulkan
// driver should say so and exit, not crash the window it just opened.
// -----------------------------------------------------------------------------

namespace vk1 {

namespace {

constexpr const char* kValidationLayer = "VK_LAYER_KHRONOS_validation";

VKAPI_ATTR VkBool32 VKAPI_CALL on_validation(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                             VkDebugUtilsMessageTypeFlagsEXT,
                                             const VkDebugUtilsMessengerCallbackDataEXT* data,
                                             void*) {
    if (severity < VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        return VK_FALSE;
    }
    std::fprintf(stderr, "vulkan_v1 validation: %s\n",
                 data->pMessage != nullptr ? data->pMessage : "");
    return VK_FALSE;
}

} // namespace

void Context::log_failure(const char* what) const {
    std::fprintf(stderr, "vulkan_v1: %s failed\n", what);
}

uint32_t Context::find_memory_type(uint32_t type_bits, VkMemoryPropertyFlags wanted) const {
    VkPhysicalDeviceMemoryProperties properties{};
    vkGetPhysicalDeviceMemoryProperties(physical_device_, &properties);
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        if ((type_bits & (1u << i)) != 0
            && (properties.memoryTypes[i].propertyFlags & wanted) == wanted) {
            return i;
        }
    }
    return ~0u;
}

bool Context::create(GLFWwindow* window, uint32_t width, uint32_t height) {
    uint32_t required_count = 0;
    const char* const* required = glfwGetRequiredInstanceExtensions(&required_count);
    if (required == nullptr || required_count == 0) {
        std::fprintf(stderr, "vulkan_v1: GLFW could not name the Vulkan instance extensions\n");
        return false;
    }
    if (!create_instance(required, required_count)) {
        return false;
    }
    if (glfwCreateWindowSurface(instance_, window, nullptr, &surface_) != VK_SUCCESS
        || surface_ == VK_NULL_HANDLE) {
        std::fprintf(stderr, "vulkan_v1: could not create the window surface\n");
        return false;
    }
    pending_width_ = width;
    pending_height_ = height;
    if (!pick_device() || !create_device()) {
        return false;
    }
    if (!create_swapchain() || !create_render_pass() || !create_depth_resources()
        || !create_framebuffers() || !create_frame_objects() || !create_query_pool()) {
        return false;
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
        // V1's tokens are unorm8 rather than packed, so 1.1 is enough and the
        // shaders are compiled for the same target.
        app.apiVersion = VK_API_VERSION_1_1;

        VkInstanceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        info.pApplicationInfo = &app;
        info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
        info.ppEnabledExtensionNames = extensions.data();
        if (with_validation) {
            info.enabledLayerCount = 1;
            info.ppEnabledLayerNames = &kValidationLayer;
        }
        return vkCreateInstance(&info, nullptr, &instance_) == VK_SUCCESS;
    };

#ifndef NDEBUG
    // Validation turns every mistake the other three files can make into a named
    // line instead of a black window, so a debug build asks for it -- unless the
    // run is a measurement and the layer's own cost would be in the wall time.
    // With the extension out of the list, `try_create(false)` is the path below and
    // no messenger is made either.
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
#endif
    if (try_create(false)) {
        return true;
    }
    log_failure("vkCreateInstance");
    return false;
}

bool Context::create_debug_messenger() {
#ifndef NDEBUG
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
    info.pfnUserCallback = on_validation;
    return create(instance_, &info, nullptr, &debug_messenger_) == VK_SUCCESS;
#else
    return true;
#endif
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
        bool has_swapchain = false;
        for (const VkExtensionProperties& extension : available) {
            if (std::strcmp(extension.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) {
                has_swapchain = true;
                break;
            }
        }
        if (!has_swapchain) {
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

    const char* extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkPhysicalDeviceFeatures features{};

    VkDeviceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    info.queueCreateInfoCount = static_cast<uint32_t>(queues.size());
    info.pQueueCreateInfos = queues.data();
    info.enabledExtensionCount = 1;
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
    allocation.commandBufferCount = 1;
    if (vkAllocateCommandBuffers(device_, &allocation, &command_buffer_) != VK_SUCCESS) {
        log_failure("vkAllocateCommandBuffers");
        return false;
    }

    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    if (vkCreateSemaphore(device_, &semaphore, nullptr, &image_available_) != VK_SUCCESS
        || vkCreateSemaphore(device_, &semaphore, nullptr, &render_finished_) != VK_SUCCESS) {
        log_failure("vkCreateSemaphore");
        return false;
    }

    VkFenceCreateInfo fence{};
    fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;  // the first frame has nothing to wait for
    if (vkCreateFence(device_, &fence, nullptr, &in_flight_) != VK_SUCCESS) {
        log_failure("vkCreateFence");
        return false;
    }
    return true;
}

void Context::wait_idle() {
    if (device_ != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device_);
    }
}

// Two timestamp slots, one frame's worth. A device without timestamp support is
// not an error: the driver then reports wall time only, which is still enough to
// see whether --novsync moved anything.
bool Context::create_query_pool() {
    if (device_ == VK_NULL_HANDLE || physical_device_ == VK_NULL_HANDLE) {
        return true;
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
    info.queryCount = 2;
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
        if (in_flight_ != VK_NULL_HANDLE) vkDestroyFence(device_, in_flight_, nullptr);
        if (render_finished_ != VK_NULL_HANDLE) vkDestroySemaphore(device_, render_finished_, nullptr);
        if (image_available_ != VK_NULL_HANDLE) vkDestroySemaphore(device_, image_available_, nullptr);
        if (command_pool_ != VK_NULL_HANDLE) vkDestroyCommandPool(device_, command_pool_, nullptr);
        if (query_pool_ != VK_NULL_HANDLE) vkDestroyQueryPool(device_, query_pool_, nullptr);
        destroy_swapchain_views();
        if (render_pass_ != VK_NULL_HANDLE) vkDestroyRenderPass(device_, render_pass_, nullptr);
        vkDestroyDevice(device_, nullptr);
    }
    in_flight_ = VK_NULL_HANDLE;
    render_finished_ = VK_NULL_HANDLE;
    image_available_ = VK_NULL_HANDLE;
    command_pool_ = VK_NULL_HANDLE;
    query_pool_ = VK_NULL_HANDLE;
    command_buffer_ = VK_NULL_HANDLE;
    render_pass_ = VK_NULL_HANDLE;
    device_ = VK_NULL_HANDLE;
    physical_device_ = VK_NULL_HANDLE;

    if (surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(instance_, surface_, nullptr);
    }
    surface_ = VK_NULL_HANDLE;
#ifndef NDEBUG
    if (debug_messenger_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
        auto destroy_messenger = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroy_messenger != nullptr) {
            destroy_messenger(instance_, debug_messenger_, nullptr);
        }
    }
    debug_messenger_ = VK_NULL_HANDLE;
#endif
    if (instance_ != VK_NULL_HANDLE) {
        vkDestroyInstance(instance_, nullptr);
    }
    instance_ = VK_NULL_HANDLE;
}

} // namespace vk1
