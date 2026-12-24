// The one translation unit that compiles Vulkan Memory Allocator.
//
// `VMA_IMPLEMENTATION` must be defined in exactly one place and before the
// header: VMA is header-only by contract, and defining it in two files gives two
// copies of every function, which the linker refuses. `Glob("src/client/*.cpp")`
// picks this file up, so the build needs no change for it.
//
// Nothing else in src/client defines it; if that ever stops being true, the error
// is a duplicate symbol in every VMA entry point, which is loud enough to find.

#define VMA_IMPLEMENTATION
#include "src/client/render/vk_allocator.hpp"

#include <cstdio>

namespace vk1 {

bool create_allocator(VkInstance instance, VkPhysicalDevice physical_device, VkDevice device,
                      VmaAllocator& allocator) {
    allocator = VK_NULL_HANDLE;

    VmaAllocatorCreateInfo info{};
    info.instance = instance;
    info.physicalDevice = physical_device;
    info.device = device;
    // The instance asks for 1.2 (vk_context.cpp), and VMA validates this against
    // the instance's version: claiming more than the instance asked for is an
    // error at creation, not a silent downgrade.
    info.vulkanApiVersion = VK_API_VERSION_1_2;

    if (vmaCreateAllocator(&info, &allocator) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: vmaCreateAllocator failed\n");
        allocator = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

void destroy_allocator(VmaAllocator& allocator) {
    if (allocator == VK_NULL_HANDLE) {
        return;
    }
    // VMA reports leaked allocations here rather than at device destruction, where
    // the driver would say only that memory was still mapped to a device.
    vmaDestroyAllocator(allocator);
    allocator = VK_NULL_HANDLE;
}

} // namespace vk1
