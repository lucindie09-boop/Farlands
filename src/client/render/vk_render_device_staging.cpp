// The upload path's staging arena: mapped host-visible blocks the frame thread writes a
// surface into, which the GPU reads and hands back when its fence signals.
//
// Split out of `vk_render_device_upload.cpp` at the 500-line cap; the upload half decides
// what to copy and when, this half owns the memory those copies read. See that file's
// comment for why the bytes are written here once instead of being copied at flush.

#include "src/client/render/vk_render_device.hpp"

#include <cstdio>
#include <utility>
#include <vector>

namespace vk1 {

// How much staging one block holds. A block is reused for the whole run, so this is a cap on
// how often a new one is asked for rather than a per-frame cost; a surface larger than it
// gets a block of its own, because one surface's bytes are contiguous.
constexpr VkDeviceSize kStagingBlockBytes = static_cast<VkDeviceSize>(4) * 1024u * 1024u;
// Blocks kept for reuse. At most four batches are in flight, so this holds those plus a
// spare without keeping a leak's worth of memory.
constexpr size_t kMaxFreeBlocks = 8;

bool VulkanRenderDevice::staging_write(VkDeviceSize size, VkDeviceSize& offset,
                                       VkBuffer& buffer, uint8_t*& data) {
    if (size == 0) {
        return false;
    }
    const VkDeviceSize want = size > kStagingBlockBytes ? size : kStagingBlockBytes;
    StagingBlock* block = staging_blocks_.empty() ? nullptr : &staging_blocks_.back();
    if (block != nullptr) {
        // `used` is 4-aligned before a write lands (below), so the fit check
        // has to be against the aligned offset: checking the raw `used` lets a
        // write that only fit unaligned run up to three bytes past the block.
        const VkDeviceSize aligned = (block->used + 3u) / 4u * 4u;
        if (aligned >= block->capacity || block->capacity - aligned < size) {
            block = nullptr;
        }
    }
    if (block == nullptr) {
        // A landed block first: its memory is back from the GPU and it is already mapped.
        for (size_t i = 0; i < free_blocks_.size(); ++i) {
            if (free_blocks_[i].capacity < want) {
                continue;
            }
            free_blocks_[i].used = 0;
            staging_blocks_.push_back(std::move(free_blocks_[i]));
            free_blocks_[i] = std::move(free_blocks_.back());
            free_blocks_.pop_back();
            block = &staging_blocks_.back();
            break;
        }
    }
    if (block == nullptr) {
        StagingBlock fresh;
        if (!create_buffer(want, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, fresh.buffer,
                           fresh.allocation)) {
            return false;
        }
        fresh.capacity = want;
        if (vmaMapMemory(context_->allocator(), fresh.allocation, &fresh.mapped) != VK_SUCCESS) {
            std::fprintf(stderr, "vulkan_v1: a staging block could not be mapped\n");
            vmaDestroyBuffer(context_->allocator(), fresh.buffer, fresh.allocation);
            return false;
        }
        staging_blocks_.push_back(std::move(fresh));
        block = &staging_blocks_.back();
    }
    block->used = (block->used + 3u) / 4u * 4u;
    offset = block->used;
    buffer = block->buffer;
    data = static_cast<uint8_t*>(block->mapped) + block->used;
    block->used += size;
    return true;
}

void VulkanRenderDevice::release_blocks(std::vector<StagingBlock>&& blocks) {
    for (StagingBlock& block : blocks) {
        if (block.buffer == VK_NULL_HANDLE) {
            continue;
        }
        block.used = 0;
        if (free_blocks_.size() >= kMaxFreeBlocks) {
            vmaUnmapMemory(context_->allocator(), block.allocation);
            vmaDestroyBuffer(context_->allocator(), block.buffer, block.allocation);
            continue;
        }
        free_blocks_.push_back(std::move(block));
    }
}

void VulkanRenderDevice::destroy_blocks() {
    const auto drop = [this](StagingBlock& block) {
        if (block.buffer == VK_NULL_HANDLE) {
            return;
        }
        if (block.mapped != nullptr) {
            vmaUnmapMemory(context_->allocator(), block.allocation);
        }
        vmaDestroyBuffer(context_->allocator(), block.buffer, block.allocation);
        block = StagingBlock{};
    };
    for (StagingBlock& block : staging_blocks_) {
        drop(block);
    }
    staging_blocks_.clear();
    for (StagingBlock& block : free_blocks_) {
        drop(block);
    }
    free_blocks_.clear();
}

} // namespace vk1
