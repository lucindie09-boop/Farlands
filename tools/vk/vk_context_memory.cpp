// The device's memory budget, for the stats line's `vram:` reading.
//
// VK_EXT_memory_budget is enabled at device creation only when the picked
// device offers it (vk_context.cpp's pick_device/create_device), so this
// answers false rather than zeros on a device without it: a zero budget
// would print as "0 MB used of 0 MB", which reads as a broken card, not as
// "no data".
//
// heapUsage is the process's own estimated usage and heapBudget the driver's
// guideline for what this process may take before allocations start failing
// or slowing down -- on a shared 8 GB card the second number is what a run
// has to fit inside, so both are reported, summed over the device-local
// heaps (the ones vertex slabs and render targets live on).

#include "tools/vk/vk_context.hpp"

namespace vk1 {

bool Context::device_memory_budget_mb(double& used_mb, double& budget_mb) const {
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

} // namespace vk1
