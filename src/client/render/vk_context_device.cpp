// -----------------------------------------------------------------------------
// ContextDevice: the objects that live as long as the window does — instance,
// surface, device, allocator, pipeline cache — and their teardown.
//
// The order here is the only order that works: the surface needs an instance made
// with the extensions the window asks for, the device needs the surface (it picks
// the present queue), and the swapchain needs both.
//
// Failure is a message and a false, never an abort: a machine with no Vulkan
// driver should say so and exit, not crash the window it just opened.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_context_device.hpp"

#include "src/client/base/vk_window.hpp"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vk1 {

namespace {

constexpr const char* kValidationLayer = "VK_LAYER_KHRONOS_validation";

// Older Vulkan headers predate VK_KHR_portability_subset; the extension's
// name string is fixed by the spec, so the fallback is the same request.
#ifndef VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME
#define VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME "VK_KHR_portability_subset"
#endif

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

void ContextDevice::flag_validation_unavailable() {
    g_validation_unavailable.store(true, std::memory_order_relaxed);
}

bool ContextDevice::create_instance(const char* const* required, uint32_t required_count) {
    std::vector<const char*> extensions(required, required + required_count);
    // Set on __APPLE__ when the loader offers VK_KHR_portability_enumeration: the
    // instance flag below is only legal while that extension is enabled. The
    // macro check keeps a header too old to name the extension compiling.
    [[maybe_unused]] bool enumerate_portability = false;
#if defined(__APPLE__) && defined(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)
    // MoltenVK is a portability driver: the loader enumerates it only for an
    // instance that asks, which takes the ENUMERATE_PORTABILITY flag below AND
    // the two portability extensions. The window backends name them on macOS,
    // but adding them here keeps a backend that forgets from failing at
    // vkCreateInstance.
    uint32_t portability_count = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &portability_count, nullptr);
    std::vector<VkExtensionProperties> portability(portability_count);
    vkEnumerateInstanceExtensionProperties(nullptr, &portability_count,
                                           portability.data());
    for (const char* name : {VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME,
                             VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME}) {
        bool present = false;
        for (const VkExtensionProperties& extension : portability) {
            if (std::strcmp(extension.extensionName, name) == 0) {
                present = true;
                break;
            }
        }
        if (!present) {
            continue;
        }
        if (std::strcmp(name, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME) == 0) {
            enumerate_portability = true;
        }
        bool listed = false;
        for (const char* existing : extensions) {
            if (std::strcmp(existing, name) == 0) {
                listed = true;
                break;
            }
        }
        if (!listed) {
            extensions.push_back(name);
        }
    }
#endif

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
#if defined(__APPLE__) && defined(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)
        // Without this the loader hides every portability (MoltenVK) device and
        // vkEnumeratePhysicalDevices answers none. Legal only while the
        // enumeration extension is enabled, which the list above guarantees.
        if (enumerate_portability) {
            info.flags = VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
        }
#endif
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

    // Validation is compiled in both build kinds (`NDEBUG` is set by the release preset). Only the
    // default differs, and it lives in `validation_enabled_`: a measurement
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
    context_detail::log_failure("vkCreateInstance");
    return false;
}

bool ContextDevice::create_debug_messenger() {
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

bool ContextDevice::create_surface(Window* window) {
    if (window->create_surface(instance_, &surface_) != VK_SUCCESS
        || surface_ == VK_NULL_HANDLE) {
        std::fprintf(stderr, "vulkan_v1: could not create the window surface\n");
        return false;
    }
    return true;
}

bool ContextDevice::create_allocator() {
    // The free function takes the handles by reference so it can leave them null on failure;
    // this class owns all three, so it forwards its own. Qualified: the member
    // `create_allocator` would otherwise hide it.
    return vk1::create_allocator(instance_, physical_device_, device_, allocator_);
}

std::string ContextDevice::device_description() const {
    if (physical_device_ == VK_NULL_HANDLE) {
        return "no device";
    }
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical_device_, &properties);
    // driverVersion packs vendor-specific bits; print it raw alongside the name.
    char text[256];
    std::snprintf(text, sizeof(text), "%.200s (api %u.%u.%u, driver %u)", properties.deviceName,
                  VK_API_VERSION_MAJOR(properties.apiVersion),
                  VK_API_VERSION_MINOR(properties.apiVersion),
                  VK_API_VERSION_PATCH(properties.apiVersion), properties.driverVersion);
    return text;
}

std::string ContextDevice::device_name() const {
    if (physical_device_ == VK_NULL_HANDLE) return std::string();
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical_device_, &properties);
    return properties.deviceName;
}

std::string ContextDevice::device_vendor() const {
    if (physical_device_ == VK_NULL_HANDLE) return std::string();
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical_device_, &properties);
    switch (properties.vendorID) {
        case 0x10DE: return "NVIDIA";
        case 0x1002: case 0x1022: return "AMD";
        case 0x8086: return "Intel";
        case 0x13B5: return "ARM";
        case 0x5143: return "Qualcomm";
        case 0x1010: return "Imagination Technologies";
        case 0x144D: return "Samsung";
        case 0x1AE0: return "Google";
        default: return std::string();
    }
}

bool ContextDevice::device_memory_budget_mb(double& used_mb, double& budget_mb) const {
    used_mb = -1.0;
    budget_mb = -1.0;
    if (physical_device_ == VK_NULL_HANDLE || !memory_budget_) {
        return false;
    }
    VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{};
    budget.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
    VkPhysicalDeviceMemoryProperties2 properties{};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2;
    properties.pNext = &budget;
    vkGetPhysicalDeviceMemoryProperties2(physical_device_, &properties);

    uint64_t used = 0;
    uint64_t total = 0;
    for (uint32_t i = 0; i < properties.memoryProperties.memoryHeapCount; ++i) {
        if ((properties.memoryProperties.memoryHeaps[i].flags
             & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) == 0) {
            continue;
        }
        used += budget.heapUsage[i];
        total += budget.heapBudget[i];
    }
    if (total == 0) {
        return false;
    }
    constexpr double kMiB = 1024.0 * 1024.0;
    used_mb = static_cast<double>(used) / kMiB;
    budget_mb = static_cast<double>(total) / kMiB;
    return true;
}

// The pipeline cache pair lives in vk_context_device_cache.cpp: the disk-backed
// create and the write-back destroy are one responsibility, the rest of this
// file is instance, device, queues and teardown.

void ContextDevice::wait_idle() const {
    if (device_ != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device_);
    }
}

void ContextDevice::destroy() {
    destroy_pipeline_cache();
    // After every buffer and image taken from it, before the device it belongs
    // to. VMA reports anything still allocated at this point.
    destroy_allocator(allocator_);
    if (device_ != VK_NULL_HANDLE) {
        vkDestroyDevice(device_, nullptr);
    }
    device_ = VK_NULL_HANDLE;
    allocator_ = VK_NULL_HANDLE;
    queue_ = VK_NULL_HANDLE;
    present_queue_ = VK_NULL_HANDLE;
    physical_device_ = VK_NULL_HANDLE;
    graphics_family_ = ~0u;
    present_family_ = ~0u;
    memory_budget_ = false;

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
    pipeline_cache_path_.clear();
}

} // namespace vk1
