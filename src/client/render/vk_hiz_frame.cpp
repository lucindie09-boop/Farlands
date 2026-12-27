// The Hi-Z occlusion pass's per-frame half: the CPU writes this slot's draw
// list into the mapped buffer during the draw walk, the GPU reads it (and
// writes the verdicts) at the end of the same frame's command buffer, and the
// walk consults the verdicts a frame or two later. See vk_hiz.hpp for the
// contract and vk_hiz.cpp for the objects.

#include "src/client/render/vk_hiz.hpp"

#include "src/client/render/vk_context.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace vk1 {
namespace detail {
namespace {

VkDeviceSize align_up(VkDeviceSize value, VkDeviceSize alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

// Drawables that close are never occlusion-culled: the pyramid is a frame old
// and a near box's parallax is the largest, so the exempt radius is generous --
// four chunks. Anything past it gets the full test.
constexpr float kNearExemptBlocks = 128.0f;

VkMemoryBarrier shaderBarrier(VkAccessFlags src, VkAccessFlags dst) {
    VkMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    barrier.srcAccessMask = src;
    barrier.dstAccessMask = dst;
    return barrier;
}

} // namespace

void HizOcclusion::begin_frame(uint32_t slot) {
    current_slot_ = slot % kSlots;
    frame_draws_.store(0, std::memory_order_relaxed);
    // This slot's previous submission has completed (context's begin_frame
    // waited its fence before the flush ran), so its retired buffers and its
    // descriptor rewrite are safe now -- a rebuild during the walk defers both
    // here rather than touching resources a pending command buffer names.
    for (const RetiredBuffer& retired : retired_[current_slot_]) {
        if (retired.buffer != VK_NULL_HANDLE && allocator_ != VK_NULL_HANDLE) {
            vmaDestroyBuffer(allocator_, retired.buffer, retired.allocation);
        }
    }
    retired_[current_slot_].clear();
    if (descriptors_pending_[current_slot_]) {
        write_slot_descriptors(current_slot_);
        descriptors_pending_[current_slot_] = false;
    }
}

void HizOcclusion::write_slot_descriptors(uint32_t slot) {
    // Test set bindings 1 and 2: the slot buffer's draw and verdict regions.
    // Called after every buffer (re)build; the ranges move with the capacity.
    const SlotBuffers& buffers = slots_[slot];
    if (buffers.buffer == VK_NULL_HANDLE || buffers.mapped == nullptr) {
        return;
    }
    VkDescriptorBufferInfo draw_info{};
    draw_info.buffer = buffers.buffer;
    draw_info.offset = 0;
    draw_info.range = static_cast<VkDeviceSize>(buffers.capacity) * 32u;
    VkDescriptorBufferInfo verdict_info{};
    verdict_info.buffer = buffers.buffer;
    verdict_info.offset = static_cast<VkDeviceSize>(buffers.verdicts_offset);
    verdict_info.range = static_cast<VkDeviceSize>(buffers.capacity) * 4u;
    VkWriteDescriptorSet writes[2]{};
    writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[0].dstSet = test_sets_[slot];
    writes[0].dstBinding = 1;
    writes[0].descriptorCount = 1;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[0].pBufferInfo = &draw_info;
    writes[1] = writes[0];
    writes[1].dstBinding = 2;
    writes[1].pBufferInfo = &verdict_info;
    vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
}

bool HizOcclusion::rebuild_slot_buffers(Context& context, uint32_t slot,
                                        uint32_t capacity) {
    SlotBuffers& buffers = slots_[slot];
    if (buffers.buffer != VK_NULL_HANDLE) {
        // Unmap now (host-side, always safe) but retire the buffer itself:
        // the slot's last submission may still read it through the bound
        // descriptor set. begin_frame destroys it once that fence has passed.
        vmaUnmapMemory(context.allocator(), buffers.allocation);
        retired_[slot].push_back({buffers.buffer, buffers.allocation});
        buffers = SlotBuffers{};
    }
    // Draws: two vec4 (32 B) per run key. Verdicts: one u32 per key,
    // offset-aligned for the descriptor's storage offset rules.
    const VkDeviceSize draws_bytes = static_cast<VkDeviceSize>(capacity) * 32u;
    const VkDeviceSize verdicts_offset = align_up(draws_bytes, 256);
    const VkDeviceSize total = verdicts_offset + static_cast<VkDeviceSize>(capacity) * 4u;
    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = total;
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT
                            | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo info{};
    if (vmaCreateBuffer(context.allocator(), &buffer_info, &allocation_info,
                        &buffers.buffer, &buffers.allocation, &info) != VK_SUCCESS
        || info.pMappedData == nullptr) {
        std::fprintf(stderr, "hiz: the draw/verdict buffer failed\n");
        buffers.buffer = VK_NULL_HANDLE;
        return false;
    }
    buffers.mapped = info.pMappedData;
    buffers.capacity = capacity;
    buffers.verdicts_offset = static_cast<size_t>(verdicts_offset);
    // Fresh verdicts read "visible": a slot the GPU has never answered for
    // must draw, not disappear. The draw region needs no init -- the shader
    // guards on the pushed count.
    uint32_t* verdicts = reinterpret_cast<uint32_t*>(
        static_cast<uint8_t*>(buffers.mapped) + buffers.verdicts_offset);
    for (uint32_t i = 0; i < capacity; ++i) {
        verdicts[i] = 1u;
    }
    // The set rewrite waits for the same safe point as the buffer destroy:
    // record() flushes it for the slot being recorded, begin_frame for the
    // other. Until then the set still names the retired buffer, which stays
    // alive precisely so that binding remains valid.
    descriptors_pending_[slot] = true;
    return true;
}

bool HizOcclusion::ensure_capacity(Context& context, uint32_t drawables) {
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        if (drawables <= slots_[slot].capacity) {
            continue;
        }
        uint32_t capacity = slots_[slot].capacity == 0 ? kInitialCapacity
                                                       : slots_[slot].capacity;
        while (capacity < drawables) {
            capacity *= 2;
        }
        if (!rebuild_slot_buffers(context, slot, capacity)) {
            return false;
        }
    }
    return true;
}

void HizOcclusion::add_draw(const float bmin[3], const float bmax[3], uint32_t key) {
    SlotBuffers& buffers = slots_[current_slot_];
    if (buffers.mapped == nullptr || key >= buffers.capacity) {
        return;
    }
    // The walk runs on pool threads, so the entry index is reserved by
    // compare-exchange: entries are order-independent (each carries its own
    // key), and the count can never pass the capacity because the exchange
    // only succeeds while it is under it.
    uint32_t slot = frame_draws_.load(std::memory_order_relaxed);
    while (slot < buffers.capacity) {
        if (frame_draws_.compare_exchange_weak(slot, slot + 1,
                                               std::memory_order_relaxed)) {
            break;
        }
    }
    if (slot >= buffers.capacity) {
        return;
    }
    // Two vec4 per entry, matching HizDraw in hiz_test.comp: lo = min xyz +
    // the caller's run key, hi = max xyz. The key is opaque here -- the
    // verdict lands at verdicts[key] and the walk reads the same index.
    float* entry = static_cast<float*>(buffers.mapped)
                   + static_cast<size_t>(slot) * 8u;
    entry[0] = bmin[0];
    entry[1] = bmin[1];
    entry[2] = bmin[2];
    entry[3] = static_cast<float>(key);
    entry[4] = bmax[0];
    entry[5] = bmax[1];
    entry[6] = bmax[2];
    entry[7] = 0.0f;
}

void HizOcclusion::add_draws(const float* bounds, const uint32_t* keys,
                             uint32_t count) {
    SlotBuffers& buffers = slots_[current_slot_];
    if (buffers.mapped == nullptr || count == 0) {
        return;
    }
    // One reservation for the batch: the count advances by however many entries
    // fit, so a batch straddling the capacity fills it exactly like repeated
    // add_draw calls would have. A failed exchange hands back the live count in
    // `slot`, so the retry recomputes the room against it.
    uint32_t slot = frame_draws_.load(std::memory_order_relaxed);
    uint32_t take = 0;
    for (;;) {
        const uint32_t room =
            slot < buffers.capacity ? buffers.capacity - slot : 0;
        take = std::min(count, room);
        if (take == 0
            || frame_draws_.compare_exchange_weak(slot, slot + take,
                                                  std::memory_order_relaxed)) {
            break;
        }
    }
    if (take == 0) {
        return;
    }
    float* entry = static_cast<float*>(buffers.mapped)
                   + static_cast<size_t>(slot) * 8u;
    for (uint32_t e = 0; e < take; ++e, entry += 8) {
        entry[0] = bounds[e * 6 + 0];
        entry[1] = bounds[e * 6 + 1];
        entry[2] = bounds[e * 6 + 2];
        entry[3] = static_cast<float>(keys[e]);
        entry[4] = bounds[e * 6 + 3];
        entry[5] = bounds[e * 6 + 4];
        entry[6] = bounds[e * 6 + 5];
        entry[7] = 0.0f;
    }
}

void HizOcclusion::note_visible(uint32_t key) {
    SlotBuffers& buffers = slots_[current_slot_];
    if (buffers.mapped == nullptr || key >= buffers.capacity) {
        return;
    }
    uint32_t* verdicts = reinterpret_cast<uint32_t*>(
        static_cast<uint8_t*>(buffers.mapped) + buffers.verdicts_offset);
    verdicts[key] = 1u;
}

bool HizOcclusion::occluded(uint32_t key) const {
    const SlotBuffers& buffers = slots_[current_slot_];
    if (buffers.mapped == nullptr || key >= buffers.capacity) {
        return false;
    }
    const uint32_t* verdicts = reinterpret_cast<const uint32_t*>(
        static_cast<const uint8_t*>(buffers.mapped) + buffers.verdicts_offset);
    return verdicts[key] == 0u;
}

void HizOcclusion::record(Context& context, VkCommandBuffer cmd,
                          const float view_projection[16], const float eye[3]) {
    // Read once: the walk's compare-exchanges are done by the time record()
    // runs (the flush joins its slices first), so this is the final count.
    const uint32_t frame_draws = frame_draws_.load(std::memory_order_relaxed);
    if (!enabled_ || !active_ || frame_draws == 0 || cmd == VK_NULL_HANDLE) {
        return;
    }
    const VkExtent2D extent = context.scene_extent();
    if (extent.width == 0 || extent.height == 0
        || !sync_pyramid(context, extent.width, extent.height)) {
        return;
    }
    const VkImageView depth_view = context.hiz_depth_view();
    const VkImage depth_image = context.hiz_depth_image();
    if (depth_view == VK_NULL_HANDLE || depth_image == VK_NULL_HANDLE) {
        return;  // the depth format cannot be sampled: the pass stays off
    }
    const uint32_t slot = current_slot_;
    // A rebuild during this frame's walk deferred the set rewrite: this slot's
    // previous submission already completed at begin_frame's fence wait, so
    // writing now -- before the bind below -- is the last safe moment.
    if (descriptors_pending_[slot]) {
        write_slot_descriptors(slot);
        descriptors_pending_[slot] = false;
    }
    const bool msaa = context.sample_count_flag() != VK_SAMPLE_COUNT_1_BIT;
    const uint32_t samples = context.sample_count();

    // The scene pass just closed: its depth writes are complete and the image
    // sits in the layout the pass's finalLayout named. One barrier makes it
    // shader-readable for the resolve.
    VkImageMemoryBarrier depth_barrier{};
    depth_barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    depth_barrier.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    depth_barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    depth_barrier.oldLayout = msaa ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                                   : VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    depth_barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    depth_barrier.image = depth_image;
    depth_barrier.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
                         1, &depth_barrier);

    // The pyramid lives in GENERAL from its first use on; the one transition
    // is recorded the first time this image exists.
    if (!pyramid_general_) {
        VkImageMemoryBarrier first{};
        first.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        first.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        first.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        first.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        first.image = pyramid_image_;
        first.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, pyramid_mips_, 0, 1};
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0,
                             nullptr, 1, &first);
        pyramid_general_ = true;
    }

    // The pyramid sets' bindings are written at build time and re-written only
    // when the scene depth view changes (a scene-resource rebuild at the same
    // extent): updating a set a pending command buffer still references is a
    // spec violation, so the steady state writes nothing.
    if (depth_view != written_depth_view_) {
        write_pyramid_sets(depth_view);
    }

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
                      msaa ? resolve_msaa_pipeline_ : resolve_pipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_layout_, 0, 1,
                            &pyramid_sets_[0], 0, nullptr);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_layout_, 1, 1,
                            &test_sets_[slot], 0, nullptr);
    const uint32_t resolve_dims[4] = {extent.width, extent.height, samples, 0};
    vkCmdPushConstants(cmd, pipeline_layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                       sizeof(resolve_dims), resolve_dims);
    vkCmdDispatch(cmd, (extent.width + 15u) / 16u, (extent.height + 15u) / 16u, 1);

    // The mip chain: each level max-reduces the one under it. A memory barrier
    // between dispatches orders the writes the next level reads; the storage
    // binding is retargeted to the level's own view before each dispatch.
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, mip_pipeline_);
    VkMemoryBarrier between = shaderBarrier(VK_ACCESS_SHADER_WRITE_BIT,
                                            VK_ACCESS_SHADER_READ_BIT);
    for (uint32_t level = 1; level < pyramid_mips_; ++level) {
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &between, 0,
                             nullptr, 0, nullptr);
        // Level L's own set: its storage binding is mip L's view, fixed at
        // sync time -- there is no retargeting a bound set between dispatches.
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_layout_, 0, 1,
                                &pyramid_sets_[level], 0, nullptr);
        // hiz_mip.comp wants the SOURCE level's dims: the mip chain is
        // ceil-halved, so `base >> level` would describe a smaller image than
        // the one being written on odd extents.
        const uint32_t src_w = hiz_mip_extent(pyramid_w_, level - 1u);
        const uint32_t src_h = hiz_mip_extent(pyramid_h_, level - 1u);
        const uint32_t dst_w = hiz_mip_extent(pyramid_w_, level);
        const uint32_t dst_h = hiz_mip_extent(pyramid_h_, level);
        const uint32_t dims[4] = {src_w, src_h, level, 0};
        vkCmdPushConstants(cmd, pipeline_layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                           sizeof(dims), dims);
        vkCmdDispatch(cmd, (dst_w + 7u) / 8u, (dst_h + 7u) / 8u, 1);
    }
    // The test reads every level's product; the last mip's writes need the
    // same ordering the chain's interior got.
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &between, 0,
                         nullptr, 0, nullptr);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, test_pipeline_);
    struct TestPush {
        float view_projection[16];
        float params[4];
        float eye[4];
    } push{};
    std::memcpy(push.view_projection, view_projection, sizeof(push.view_projection));
    push.params[0] = static_cast<float>(extent.width);
    push.params[1] = static_cast<float>(extent.height);
    push.params[2] = kNearExemptBlocks;
    push.params[3] = static_cast<float>(frame_draws);
    push.eye[0] = eye[0];
    push.eye[1] = eye[1];
    push.eye[2] = eye[2];
    push.eye[3] = 0.0f;
    vkCmdPushConstants(cmd, pipeline_layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                       sizeof(push), &push);
    vkCmdDispatch(cmd, (frame_draws + 63u) / 64u, 1u, 1u);
    // The mark closes the interval the dispatches just filled: "hiz" in the
    // gpu-passes line is the pyramid build plus the visibility test.
    context.record_gpu_pass("hiz");
}

} // namespace detail
} // namespace vk1
