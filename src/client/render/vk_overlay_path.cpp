// The pose path's markers: their geometry, their host buffer and their draw. Split from
// vk_overlay.cpp at the line cap; the pipelines they draw with are in vk_overlay_pipelines.cpp.
// See vk_overlay.hpp for what the markers are and why they get their own pipeline.

#include "src/client/render/vk_overlay.hpp"

#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_overlay_internal.hpp"

#include <cstdio>
#include <cstring>

namespace vk1 {

bool Overlay::ensure_path_capacity(VkDeviceSize bytes) {
    // Same slot rule as `ensure_capacity`: only the frame's own slot's buffer is touched,
    // and its previous GPU use is two frames back, already waited on.
    const uint32_t slot = context_->frame_slot();
    if (path_buffer_[slot] != VK_NULL_HANDLE && path_capacity_[slot] >= bytes) {
        return true;
    }
    if (path_buffer_[slot] != VK_NULL_HANDLE) {
        vmaDestroyBuffer(context_->allocator(), path_buffer_[slot], path_allocation_[slot]);
        path_buffer_[slot] = VK_NULL_HANDLE;
        path_allocation_[slot] = VK_NULL_HANDLE;
    }
    const VkDeviceSize size = (bytes + 4095) & ~VkDeviceSize(4095);
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = size;
    buffer_info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    if (vmaCreateBuffer(context_->allocator(), &buffer_info, &allocation_info,
                        &path_buffer_[slot], &path_allocation_[slot], nullptr) != VK_SUCCESS) {
        std::fprintf(stderr, "overlay: vmaCreateBuffer(%llu) failed for the path markers\n",
                     static_cast<unsigned long long>(size));
        path_buffer_[slot] = VK_NULL_HANDLE;
        path_allocation_[slot] = VK_NULL_HANDLE;
        return false;
    }
    path_capacity_[slot] = size;
    return true;
}

void Overlay::add_path_cube(const farlands::Vec3& min, const farlands::Vec3& max,
                            const float colour[4]) {
    // The unit cube's six faces, scaled and shifted into place: 36 vertices, the same list
    // the fill row keeps as `fill_positions_`, with the marker's own rgba this time -- the
    // alpha is the colour's, which is what the game's albedo carries into its additive blend.
    const uint32_t base =
        static_cast<uint32_t>(path_verts_.size() / kFloatsPerVertex);
    const float sx = max.x - min.x;
    const float sy = max.y - min.y;
    const float sz = max.z - min.z;
    for (size_t i = 0; i + 2 < fill_positions_.size(); i += 3) {
        path_verts_.push_back(min.x + fill_positions_[i] * sx);
        path_verts_.push_back(min.y + fill_positions_[i + 1] * sy);
        path_verts_.push_back(min.z + fill_positions_[i + 2] * sz);
        path_verts_.push_back(colour[0]);
        path_verts_.push_back(colour[1]);
        path_verts_.push_back(colour[2]);
        path_verts_.push_back(colour[3]);
    }
    for (uint32_t i = 0; i < 36; ++i) {
        path_indices_.push_back(base + i);
    }
}

void Overlay::record_path_markers(VkCommandBuffer cmd, const float view_projection[16]) {
    if (path_verts_.empty() || path_pipeline_ == VK_NULL_HANDLE) {
        return;
    }
    const VkDeviceSize vertex_bytes =
        static_cast<VkDeviceSize>(path_verts_.size() * sizeof(float));
    const VkDeviceSize index_bytes =
        static_cast<VkDeviceSize>(path_indices_.size() * sizeof(uint32_t));
    bool uploaded = false;
    const uint32_t slot = context_->frame_slot();
    if (ensure_path_capacity(vertex_bytes + index_bytes)) {
        void* mapped = nullptr;
        if (vmaMapMemory(context_->allocator(), path_allocation_[slot], &mapped) == VK_SUCCESS &&
            mapped != nullptr) {
            std::memcpy(mapped, path_verts_.data(), static_cast<size_t>(vertex_bytes));
            if (index_bytes > 0) {
                std::memcpy(static_cast<char*>(mapped) + vertex_bytes, path_indices_.data(),
                            static_cast<size_t>(index_bytes));
            }
            vmaFlushAllocation(context_->allocator(), path_allocation_[slot], 0, VK_WHOLE_SIZE);
            vmaUnmapMemory(context_->allocator(), path_allocation_[slot]);
            uploaded = true;

            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, path_pipeline_);
            const VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &path_buffer_[slot], &offset);
            vkCmdBindIndexBuffer(cmd, path_buffer_[slot], vertex_bytes, VK_INDEX_TYPE_UINT32);
            vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, 64,
                               view_projection);
            vkCmdDrawIndexed(cmd, static_cast<uint32_t>(path_indices_.size()), 1, 0, 0, 0);
        }
    }
    if (uploaded) {
        path_verts_.clear();
        path_indices_.clear();
    }
}

} // namespace vk1
