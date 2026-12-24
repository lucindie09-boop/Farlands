#include "src/client/render/vk_context_targets.hpp"

#include "src/client/render/vk_context.hpp"

#include <algorithm>
#include <cstdio>

// -----------------------------------------------------------------------------
// ContextTargets' host read-backs: the two copies that take pixels off the GPU
// for the CPU to look at. `--shot`'s capture buffer copies the presented swapchain
// image; the frame tile copies the block of the scene image around the screen's
// centre for the reticle's contrast.
// -----------------------------------------------------------------------------

namespace vk1 {

void ContextTargets::record_frame_tile(VkCommandBuffer cmd, uint32_t slot) {
    if (slot >= context_detail::kFrameSlots || tile_buffer_[slot] == VK_NULL_HANDLE ||
        cmd == VK_NULL_HANDLE || extent_.width == 0) {
        return;
    }
    // The block around the screen's centre, as large as the frame allows: the reticle is drawn
    // there, and its longest row is far shorter than this. A window smaller than the block gets
    // the whole window.
    const int32_t screen_w = static_cast<int32_t>(extent_.width);
    const int32_t screen_h = static_cast<int32_t>(extent_.height);
    tile_width_ = std::min(context_detail::kFrameTileSide, screen_w);
    tile_height_ = std::min(context_detail::kFrameTileSide, screen_h);
    tile_origin_x_ = std::clamp(screen_w / 2 - tile_width_ / 2, 0, screen_w - tile_width_);
    tile_origin_y_ = std::clamp(screen_h / 2 - tile_height_ / 2, 0, screen_h - tile_height_);

    // The pass left the image readable for the chain, so the copy takes it from there and
    // hands it back in the same layout the chain's first pass expects.
    VkImageMemoryBarrier to_transfer{};
    to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_transfer.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    to_transfer.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_transfer.image = scene_image_;
    to_transfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &to_transfer);

    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageOffset = {tile_origin_x_, tile_origin_y_, 0};
    region.imageExtent = {static_cast<uint32_t>(tile_width_),
                          static_cast<uint32_t>(tile_height_), 1};
    vkCmdCopyImageToBuffer(cmd, scene_image_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           tile_buffer_[slot], 1, &region);

    VkImageMemoryBarrier back = to_transfer;
    back.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    back.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    back.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    back.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &back);
    tile_written_[slot] = true;
}

bool ContextTargets::take_frame_tile(FrameTile& tile, uint32_t slot) {
    if (slot >= context_detail::kFrameSlots || tile_buffer_[slot] == VK_NULL_HANDLE ||
        tile_mapped_[slot] == nullptr || !tile_written_[slot]) {
        return false;
    }
    // This slot's fence has signalled inside `begin_frame`, so the copy's bytes are the ones
    // its last frame wrote -- two frames old, which a reticle cannot tell.
    vmaInvalidateAllocation(owner_->device_.allocator(), tile_allocation_[slot], 0,
                            VK_WHOLE_SIZE);
    tile.bytes = static_cast<const uint8_t*>(tile_mapped_[slot]);
    tile.width = tile_width_;
    tile.height = tile_height_;
    tile.origin_x = tile_origin_x_;
    tile.origin_y = tile_origin_y_;
    tile.rgba_order = color_format_ == VK_FORMAT_R8G8B8A8_UNORM;
    return tile.width > 0 && tile.height > 0;
}

bool ContextTargets::ensure_capture_buffer() {
    if (capture_buffer_ != VK_NULL_HANDLE && capture_extent_.width == extent_.width &&
        capture_extent_.height == extent_.height) {
        return capture_mapped_ != nullptr;
    }
    if (capture_buffer_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(owner_->device_.allocator(), capture_buffer_, capture_allocation_);
        capture_buffer_ = VK_NULL_HANDLE;
        capture_allocation_ = VK_NULL_HANDLE;
        capture_mapped_ = nullptr;
    }
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(extent_.width) * extent_.height * 4u;
    VkBufferCreateInfo buffer{};
    buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer.size = bytes;
    buffer.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO;
    allocation.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT |
                       VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo info{};
    if (vmaCreateBuffer(owner_->device_.allocator(), &buffer, &allocation, &capture_buffer_,
                        &capture_allocation_, &info) != VK_SUCCESS) {
        std::fprintf(stderr, "vulkan_v1: --shot could not allocate a %llu-byte read-back\n",
                     static_cast<unsigned long long>(bytes));
        capture_buffer_ = VK_NULL_HANDLE;
        capture_allocation_ = VK_NULL_HANDLE;
        capture_mapped_ = nullptr;
        capture_extent_ = {0, 0};
        return false;
    }
    capture_mapped_ = info.pMappedData;
    capture_extent_ = extent_;
    return capture_mapped_ != nullptr;
}

bool ContextTargets::record_capture_copy(VkCommandBuffer cmd, uint32_t image_index) {
    if (!capture_enabled_ || !ensure_capture_buffer() ||
        image_index >= images_.size() || cmd == VK_NULL_HANDLE) {
        return false;
    }
    VkImageMemoryBarrier to_transfer{};
    to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_transfer.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    to_transfer.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_transfer.image = images_[image_index];
    to_transfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &to_transfer);

    // The read-back buffer is shared by every frame's copy, so this write must
    // wait on the previous submit's TRANSFER_WRITE to it -- the queue orders the
    // executions but declares no memory dependency, which validation flags as
    // WRITE_AFTER_WRITE on the second frame.
    VkBufferMemoryBarrier capture_barrier{};
    capture_barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
    capture_barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    capture_barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    capture_barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    capture_barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    capture_barrier.buffer = capture_buffer_;
    capture_barrier.offset = 0;
    capture_barrier.size = VK_WHOLE_SIZE;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 1,
                         &capture_barrier, 0, nullptr);

    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {extent_.width, extent_.height, 1};
    vkCmdCopyImageToBuffer(cmd, images_[image_index],
                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, capture_buffer_, 1, &region);

    VkImageMemoryBarrier back = to_transfer;
    back.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    back.dstAccessMask = 0;
    back.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    back.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &back);
    return true;
}

const uint8_t* ContextTargets::captured_frame(VkExtent2D& extent) {
    extent = capture_extent_;
    if (!capture_ready_ || capture_buffer_ == VK_NULL_HANDLE || capture_mapped_ == nullptr) {
        return nullptr;
    }
    vmaInvalidateAllocation(owner_->device_.allocator(), capture_allocation_, 0, VK_WHOLE_SIZE);
    return static_cast<const uint8_t*>(capture_mapped_);
}

} // namespace vk1
