// The upload batch's reusable Vulkan objects, split out of vk_render_device_upload.cpp
// so the submit path stays under the 500-line cap.
//
// A batch needs a command pool, one primary command buffer and a fence. The first version
// created and destroyed all three for every flush. They are now kept for the life of the
// device: a finished batch returns its slot, and the next flush resets the pool and fence
// and records again.

#include "src/client/render/vk_render_device.hpp"

#include <cstdio>

namespace vk1 {

bool VulkanRenderDevice::acquire_upload_objects(uint32_t queue_family, size_t& index) {
    const VkDevice device = context_->device();
    for (size_t i = 0; i < upload_objects_.size(); ++i) {
        UploadObjects& objects = upload_objects_[i];
        if (objects.in_use) {
            continue;
        }
        // The slot is free because its fence has signalled: reset both back to the state a
        // fresh pair starts in before recording the next batch into them.
        if (vkResetFences(device, 1, &objects.fence) != VK_SUCCESS
            || vkResetCommandPool(device, objects.pool, 0) != VK_SUCCESS) {
            std::fprintf(stderr, "vulkan_v1: an upload slot could not be reset\n");
            return false;
        }
        objects.in_use = true;
        index = i;
        return true;
    }

    UploadObjects objects;
    VkCommandPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool_info.queueFamilyIndex = queue_family;
    if (vkCreateCommandPool(device, &pool_info, nullptr, &objects.pool) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: vkCreateCommandPool for an upload failed\n");
        return false;
    }
    VkCommandBufferAllocateInfo allocate_info{};
    allocate_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocate_info.commandPool = objects.pool;
    allocate_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate_info.commandBufferCount = 1;
    if (vkAllocateCommandBuffers(device, &allocate_info, &objects.cmd) != VK_SUCCESS) {
        vkDestroyCommandPool(device, objects.pool, nullptr);
        std::fprintf(stderr, "vulkan_v1: vkAllocateCommandBuffers for an upload failed\n");
        return false;
    }
    VkFenceCreateInfo fence_info{};
    fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    // Unsignalled from birth: a fresh slot has nothing submitted on its fence, and a reset
    // fence must not be handed to vkQueueSubmit (strict sync validation's
    // VUID-vkQueueSubmit-fence-00063). A reused slot is reset by `acquire_upload_objects`.
    if (vkCreateFence(device, &fence_info, nullptr, &objects.fence) != VK_SUCCESS) {
        vkDestroyCommandPool(device, objects.pool, nullptr);
        std::fprintf(stderr, "vulkan_v1: vkCreateFence for an upload failed\n");
        return false;
    }
    objects.in_use = true;
    index = upload_objects_.size();
    upload_objects_.push_back(objects);
    return true;
}

void VulkanRenderDevice::destroy_upload_objects() {
    if (context_ == nullptr || context_->device() == VK_NULL_HANDLE) {
        upload_objects_.clear();
        return;
    }
    const VkDevice device = context_->device();
    for (UploadObjects& objects : upload_objects_) {
        if (objects.fence != VK_NULL_HANDLE) {
            vkDestroyFence(device, objects.fence, nullptr);
        }
        if (objects.pool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(device, objects.pool, nullptr);
        }
    }
    upload_objects_.clear();
}

} // namespace vk1
