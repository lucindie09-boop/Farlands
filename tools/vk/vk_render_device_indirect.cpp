// The indirect half of the Vulkan render device's draw path: the per-pass
// parameter/command regions (vk_indirect.hpp), the append that turns one visible
// surface into a params entry plus either a plain VkDrawIndirectCommand or a
// pending indexed draw, and the emit that groups the indexed half by
// (slab, index type) so each vkCmdDrawIndexedIndirect binds the one index
// buffer its draws share. Split from vk_render_device_draw.cpp, which keeps
// flush() and the direct-draw record_drawable.
//
#include "tools/vk/vk_render_device.hpp"

#include "tools/vk/vk_environment.hpp"
#include "tools/vk/vk_pipeline.hpp"
#include "tools/vk/vk_water.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace vk1 {

// One visible chunk-or-water surface into its pass's indirect batch. The pass
// index is the same one `record_drawable`'s `water_pass` splits on: 0 opaque,
// 1 water. A full region is emitted and refilled first, so the only false
// returns are a missing params object or a slab with no device address.
// Pushes the slab buffer list into the params object's binding-1 array when the
// slab set moved. `slabs_` is small (a handful of 16 MiB buffers), so the list
// handed over is rebuilt only on a serial change, never per surface.
void VulkanRenderDevice::sync_indirect_slabs() {
    if (indirect_ == nullptr || indirect_slabs_synced_ == slab_serial_) {
        return;
    }
    if (slabs_.size() > IndirectParams::kSlabCapacity) {
        // Past the shader's array the extra slabs' surfaces cannot be named;
        // they are skipped by `indirect_append` below rather than misdrawn.
        std::fprintf(stderr,
                     "vulkan_v1: %zu slabs exceed the indirect array's %u; surfaces in "
                     "the overflow are not drawn\n",
                     slabs_.size(), IndirectParams::kSlabCapacity);
    }
    std::vector<VkBuffer> buffers;
    buffers.reserve(slabs_.size());
    for (const Slab& slab : slabs_) {
        buffers.push_back(slab.buffer);
    }
    const uint32_t count = static_cast<uint32_t>(
        std::min<size_t>(buffers.size(), IndirectParams::kSlabCapacity));
    indirect_->sync_slabs(buffers.data(), count);
    indirect_slabs_synced_ = slab_serial_;
}

bool VulkanRenderDevice::indirect_append(VkCommandBuffer cmd, uint32_t pass,
                                         const DrawableSlot& drawable,
                                         const Surface& surface) {
    if (indirect_ == nullptr || surface.slab >= slabs_.size()
        || surface.slab >= IndirectParams::kSlabCapacity) {
        return false;
    }
    if (indirect_count_[pass] >= IndirectParams::kCapacity) {
        indirect_emit(cmd, pass);
    }
    const uint32_t slot = indirect_count_[pass];
    // The parameter block, 64 bytes, laid out exactly as the shader's
    // `struct PullDraw` in vertex_fetch.glslinc: the origin, the four streams'
    // word offsets inside the slab, and a uvec4 naming the slab, the index
    // range's word offset and the index size.
    uint8_t* entry = indirect_->params(pass) + slot * IndirectParams::kParamBytes;
    auto* origin = reinterpret_cast<float*>(entry);
    auto* stream = reinterpret_cast<uint32_t*>(entry + 16);
    auto* index = reinterpret_cast<uint32_t*>(entry + 32);
    for (int axis = 0; axis < 3; ++axis) {
        origin[axis] = drawable.transform[12 + axis];
    }
    origin[3] = 0.0f;
    for (uint32_t i = 0; i < render::kChunkStreamCount; ++i) {
        stream[i] = static_cast<uint32_t>(surface.stream_offsets[i] / 4);
    }
    index[0] = surface.slab;
    index[1] = surface.indexed ? static_cast<uint32_t>(surface.index_offset / 4) : 0;
    index[2] = surface.indexed
                   ? (surface.index_type == VK_INDEX_TYPE_UINT16 ? 2u : 4u)
                   : 0u;
    index[3] = 0;
    // pad.x marks a hardware-indexed draw: gl_VertexIndex already IS the local
    // vertex (the index buffer did the fetch), so the shader skips its own.
    std::memset(entry + 48, 0, IndirectParams::kParamBytes - 48);
    const bool hardware_indexed =
        surface.indexed && indexed_draws_ && pass == 0 && indirect_ != nullptr;
    if (hardware_indexed) {
        reinterpret_cast<uint32_t*>(entry + 48)[0] = 1;
    }
    // The draw itself: vertexCount is the INDEX count for an indexed surface
    // (the shader reads index i to find its vertex) and the vertex count for a
    // non-indexed one. firstVertex stays 0: the pull fetch adds nothing.
    // firstInstance carries the parameter-block index: the shader reads
    // gl_InstanceIndex, which survives both the batched emit and the occlusion
    // probe's one-command-per-draw calls (DrawID would reset to zero there).
    uint32_t count = surface.indexed ? surface.index_count : surface.vertex_count;
    if (draw_tiny_) {
        count = std::min<uint32_t>(3u, count);
    }
    if (hardware_indexed) {
        // Held CPU-side until emit sorts the pass by (slab, index type): an
        // indirect indexed call binds ONE index buffer, so the commands have to
        // arrive grouped. firstInstance still names this params entry.
        PendingIndexedDraw pending;
        pending.slab = surface.slab;
        pending.index_type = surface.index_type;
        pending.first_index = static_cast<uint32_t>(
            surface.index_offset / (surface.index_type == VK_INDEX_TYPE_UINT16 ? 2 : 4));
        pending.index_count = count;
        pending.first_instance = slot;
        indirect_indexed_[pass].push_back(pending);
    } else {
        VkDrawIndirectCommand* command = indirect_->commands(pass) + slot;
        command->vertexCount = count;
        command->instanceCount = 1;
        command->firstVertex = 0;
        command->firstInstance = slot;
    }
    ++indirect_count_[pass];
    drawn_vertices_ += count;
    drawn_triangles_ += count / 3;
    dist_tris_[distance_bucket(drawable)] += count / 3;
    return true;
}

uint32_t VulkanRenderDevice::distance_bucket(const DrawableSlot& drawable) const {
    if (!eye_known_) {
        return kDistBuckets - 1;
    }
    const double dx = static_cast<double>(drawable.transform[12]) - eye_[0];
    const double dy = static_cast<double>(drawable.transform[13]) - eye_[1];
    const double dz = static_cast<double>(drawable.transform[14]) - eye_[2];
    const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    const uint32_t bucket = static_cast<uint32_t>(dist / 256.0);
    return bucket < kDistBuckets ? bucket : kDistBuckets - 1;
}

// Issues the pass's accumulated draws. Plain commands go out as one
// vkCmdDrawIndirect; the indexed half is sorted by (slab, index type) first so
// each vkCmdDrawIndexedIndirect call can bind the one index buffer its draws
// share -- the slab IS the index buffer (slabs are created with
// VK_BUFFER_USAGE_INDEX_BUFFER_BIT and a surface's index range sits inside it).
// The pipeline, the three descriptor sets and nothing else: there are no vertex
// buffers to bind because the shader fetches through the parameter block.
void VulkanRenderDevice::indirect_emit(VkCommandBuffer cmd, uint32_t pass) {
    const uint32_t count = indirect_count_[pass];
    indirect_count_[pass] = 0;
    std::vector<PendingIndexedDraw>& pending = indirect_indexed_[pass];
    if ((count == 0 && pending.empty()) || indirect_ == nullptr
        || environment_buffer_ == nullptr || pipeline_ == nullptr
        || textures_ == nullptr) {
        pending.clear();
        return;
    }
    const bool water = pass == 1;
    WaterPipeline* water_pipeline = water ? water_pipeline_ : nullptr;
    if (water && water_pipeline == nullptr) {
        pending.clear();
        return;  // a water surface with no water pipeline should not exist
    }
    const VkPipeline pipeline_handle =
        water ? water_pipeline->pipeline() : pipeline_->pipeline();
    const VkPipelineLayout layout =
        water ? water_pipeline->layout() : pipeline_->layout();
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_handle);
    // Set 1 is this frame's slot: the environment keeps one buffer and set per
    // in-flight slot, and `frame_slot()` is valid for the whole frame window.
    VkDescriptorSet sets[3] = {textures_->descriptor_set(),
                               environment_buffer_->descriptor_set(context_->frame_slot()),
                               indirect_->params_set(pass)};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 3, sets, 0,
                            nullptr);
    indirect_emit_indexed(cmd, pass, pending);
    pending.clear();
    if (count == 0) {
        bound_layout_ = layout;
        return;
    }
    if (occlusion_probe_ && context_->occlusion_pool() != VK_NULL_HANDLE) {
        // The probe: one vkCmdDrawIndirect per command, each wrapped in an
        // occlusion query. firstInstance still names the parameter entry, so the
        // per-draw calls rasterise exactly what the batched call would have.
        const VkQueryPool pool = context_->occlusion_pool();
        const VkDeviceSize base = indirect_->command_offset(pass);
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t slot = context_->occlusion_next_slot();
            const VkDeviceSize offset = base + i * sizeof(VkDrawIndirectCommand);
            if (slot == UINT32_MAX) {
                vkCmdDrawIndirect(cmd, indirect_->buffer(), offset, 1,
                                  sizeof(VkDrawIndirectCommand));
                continue;
            }
            vkCmdBeginQuery(cmd, pool, slot, 0);
            vkCmdDrawIndirect(cmd, indirect_->buffer(), offset, 1,
                              sizeof(VkDrawIndirectCommand));
            vkCmdEndQuery(cmd, pool, slot);
            probe_tris_.push_back(indirect_->commands(pass)[i].vertexCount / 3);
        }
    } else {
        vkCmdDrawIndirect(cmd, indirect_->buffer(), indirect_->command_offset(pass), count,
                          sizeof(VkDrawIndirectCommand));
    }
    // The next far-field surface must see this as a change and rebind its own
    // pipeline rather than assume the draw state still matches the last record.
    bound_layout_ = layout;
}

// The indexed half of a pass's emit: `pending` is sorted by (slab, index type)
// -- stable, so a surface keeps its place among its slab-mates -- the commands
// are written into the pass's indexed region in that order, and each maximal
// run sharing a slab and index type becomes one bind + one
// vkCmdDrawIndexedIndirect. firstIndex is the surface's index range in index
// units; vertexOffset stays 0 because the stored indices are already local to
// the surface's streams. Under the occlusion probe every draw is its own call
// wrapped in a query instead, with the index buffer rebound when the group key
// changes.
void VulkanRenderDevice::indirect_emit_indexed(VkCommandBuffer cmd, uint32_t pass,
                                               std::vector<PendingIndexedDraw>& pending) {
    if (pending.empty()) {
        return;
    }
    std::stable_sort(pending.begin(), pending.end(),
                     [](const PendingIndexedDraw& a, const PendingIndexedDraw& b) {
                         return a.slab != b.slab ? a.slab < b.slab
                                                 : a.index_type < b.index_type;
                     });
    VkDrawIndexedIndirectCommand* commands = indirect_->indexed_commands(pass);
    for (size_t i = 0; i < pending.size(); ++i) {
        const PendingIndexedDraw& draw = pending[i];
        commands[i].indexCount = draw.index_count;
        commands[i].instanceCount = 1;
        commands[i].firstIndex = draw.first_index;
        commands[i].vertexOffset = 0;
        commands[i].firstInstance = draw.first_instance;
    }
    const bool probe = occlusion_probe_ && context_->occlusion_pool() != VK_NULL_HANDLE;
    const VkQueryPool pool = context_->occlusion_pool();
    const VkDeviceSize base = indirect_->indexed_command_offset(pass);
    const VkDeviceSize stride = sizeof(VkDrawIndexedIndirectCommand);
    size_t run = 0;
    while (run < pending.size()) {
        size_t end = run + 1;
        while (end < pending.size() && pending[end].slab == pending[run].slab
               && pending[end].index_type == pending[run].index_type) {
            ++end;
        }
        const PendingIndexedDraw& first = pending[run];
        vkCmdBindIndexBuffer(cmd, slabs_[first.slab].buffer, 0, first.index_type);
        if (probe) {
            for (size_t i = run; i < end; ++i) {
                const uint32_t slot = context_->occlusion_next_slot();
                const VkDeviceSize offset = base + i * stride;
                if (slot == UINT32_MAX) {
                    vkCmdDrawIndexedIndirect(cmd, indirect_->buffer(), offset, 1, stride);
                    continue;
                }
                vkCmdBeginQuery(cmd, pool, slot, 0);
                vkCmdDrawIndexedIndirect(cmd, indirect_->buffer(), offset, 1, stride);
                vkCmdEndQuery(cmd, pool, slot);
                probe_tris_.push_back(commands[i].indexCount / 3);
            }
        } else {
            vkCmdDrawIndexedIndirect(cmd, indirect_->buffer(), base + run * stride,
                                     static_cast<uint32_t>(end - run), stride);
        }
        run = end;
    }
}
} // namespace vk1
