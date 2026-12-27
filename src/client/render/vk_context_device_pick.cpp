// -----------------------------------------------------------------------------
// ContextDevice, part two: picking the physical device and creating the logical
// one. Split from vk_context_device.cpp at the file-size cap; the feature query
// here is the contract create_device below then asks for, so a device that
// cannot run the indirect path is never a candidate.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_context_device.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace vk1 {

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

        // create_device turns on a fixed feature set; a device missing any of it
        // would fail vkCreateDevice -- or, worse, pass and draw wrong -- so it is
        // not a candidate. Query the same structs the create chains.
        VkPhysicalDeviceFeatures base_features{};
        vkGetPhysicalDeviceFeatures(device, &base_features);
        VkPhysicalDeviceVulkan11Features vulkan11{};
        vulkan11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
        VkPhysicalDeviceDescriptorIndexingFeatures indexing{};
        indexing.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES;
        indexing.pNext = &vulkan11;
        VkPhysicalDeviceFeatures2 features2{};
        features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        features2.pNext = &indexing;
        vkGetPhysicalDeviceFeatures2(device, &features2);
        if (!base_features.multiDrawIndirect || !base_features.robustBufferAccess ||
            !base_features.shaderStorageBufferArrayDynamicIndexing ||
            !vulkan11.shaderDrawParameters ||
            !indexing.shaderStorageBufferArrayNonUniformIndexing) {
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

} // namespace vk1
