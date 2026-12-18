#ifndef FARLANDS_VK_ALLOCATOR_HPP
#define FARLANDS_VK_ALLOCATOR_HPP

// Vulkan Memory Allocator, and the reason V1 needs it: one `vkAllocateMemory` per
// chunk surface is fine at 182 surfaces and is not fine at a real render distance,
// because Vulkan only guarantees 4096 allocations per device. VMA suballocates
// those surfaces out of a handful of real allocations instead.
//
// The header is AMD's, installed with the SDK (`Include/vma/vk_mem_alloc.h`) or a
// Linux distribution's `libvulkan-memory-allocator-dev` (`/usr/include/vk_mem_alloc.h`),
// so this adds no dependency to the tree and no library to the link line -- exactly
// one translation unit defines `VMA_IMPLEMENTATION` (vk_allocator.cpp) and the
// rest only see the declarations.

#if __has_include(<vma/vk_mem_alloc.h>)
#include <vma/vk_mem_alloc.h>
#else
#include <vk_mem_alloc.h>
#endif
#include <vulkan/vulkan.h>

namespace vk1 {

// Created after the device and destroyed before it: the allocator holds device
// memory, so it must outlive every buffer and image taken from it and must not
// outlive the device that memory belongs to.
[[nodiscard]] bool create_allocator(VkInstance instance, VkPhysicalDevice physical_device,
                                    VkDevice device, VmaAllocator& allocator);

void destroy_allocator(VmaAllocator& allocator);

} // namespace vk1

#endif
