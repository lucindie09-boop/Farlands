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

#include "src/client/platform/vk_window.hpp"

#include "core/platform.hpp"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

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

void ContextDevice::flag_validation_unavailable() {
    g_validation_unavailable.store(true, std::memory_order_relaxed);
}

bool ContextDevice::create_instance(const char* const* required, uint32_t required_count) {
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

bool ContextDevice::pick_device() {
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

bool ContextDevice::create_device() {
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
        context_detail::log_failure("vkCreateDevice");
        return false;
    }
    vkGetDeviceQueue(device_, graphics_family_, 0, &queue_);
    vkGetDeviceQueue(device_, present_family_, 0, &present_queue_);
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

// A cache is an optimization, never a reason to lose the window: if the driver will not
// make one, every pipeline still builds uncached through VK_NULL_HANDLE.
bool ContextDevice::create_pipeline_cache() {
    std::vector<uint8_t> initial;
    size_t loaded = 0;
    if (!pipeline_cache_path_.empty()
        && farlands::active_platform().read_bytes(pipeline_cache_path_, initial)) {
        loaded = initial.size();
    }
    VkPipelineCacheCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    if (loaded > 0) {
        info.initialDataSize = loaded;
        info.pInitialData = initial.data();
    }
    VkResult result = vkCreatePipelineCache(device_, &info, nullptr, &pipeline_cache_);
    if (result != VK_SUCCESS && loaded > 0) {
        // A cache from another driver, or one truncated by a crash, is ignored: start empty
        // rather than refuse to build pipelines for the rest of the run.
        info.initialDataSize = 0;
        info.pInitialData = nullptr;
        loaded = 0;
        result = vkCreatePipelineCache(device_, &info, nullptr, &pipeline_cache_);
    }
    if (result != VK_SUCCESS) {
        pipeline_cache_ = VK_NULL_HANDLE;
        std::fprintf(stderr, "vulkan_v1: vkCreatePipelineCache failed (%d); pipelines run "
                             "uncached\n",
                     static_cast<int>(result));
        return true;
    }
    if (!pipeline_cache_path_.empty()) {
        std::printf("[v1] pipeline cache: %zu bytes loaded from %s\n", loaded,
                    pipeline_cache_path_.c_str());
        std::fflush(stdout);
    }
    return true;
}

void ContextDevice::destroy_pipeline_cache() {
    if (device_ == VK_NULL_HANDLE || pipeline_cache_ == VK_NULL_HANDLE) {
        pipeline_cache_ = VK_NULL_HANDLE;
        return;
    }
    if (!pipeline_cache_path_.empty()) {
        size_t size = 0;
        if (vkGetPipelineCacheData(device_, pipeline_cache_, &size, nullptr) == VK_SUCCESS
            && size > 0) {
            std::vector<uint8_t> data(size);
            if (vkGetPipelineCacheData(device_, pipeline_cache_, &size, data.data()) == VK_SUCCESS
                && size > 0) {
                data.resize(size);
                const size_t slash = pipeline_cache_path_.find_last_of("/\\");
                if (slash != std::string::npos) {
                    (void)farlands::active_platform().create_directories(
                        pipeline_cache_path_.substr(0, slash));
                }
                const std::string temp = pipeline_cache_path_ + ".tmp";
                if (farlands::active_platform().write_bytes(temp, data.data(), data.size())
                    && farlands::active_platform().rename_file(temp, pipeline_cache_path_)) {
                    std::printf("[v1] pipeline cache: wrote %zu bytes to %s\n", data.size(),
                                pipeline_cache_path_.c_str());
                    std::fflush(stdout);
                } else {
                    (void)farlands::active_platform().remove_file(temp);
                    std::fprintf(stderr, "vulkan_v1: could not write the pipeline cache to %s\n",
                                 pipeline_cache_path_.c_str());
                }
            }
        }
    }
    vkDestroyPipelineCache(device_, pipeline_cache_, nullptr);
    pipeline_cache_ = VK_NULL_HANDLE;
}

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
