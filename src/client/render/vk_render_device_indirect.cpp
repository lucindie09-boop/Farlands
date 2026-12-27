// The indirect half of the Vulkan render device's draw path: the per-pass
// parameter/command regions (vk_indirect.hpp), the append that turns one visible
// surface into a params entry plus either a plain VkDrawIndirectCommand or a
// pending indexed draw, and the emit that groups the indexed half by
// (slab, index type) so each vkCmdDrawIndexedIndirect binds the one index
// buffer its draws share. Split from vk_render_device_draw.cpp, which keeps
// flush() and the direct-draw record_drawable.
//
#include "src/client/render/vk_render_device.hpp"

#include "src/client/render/vk_environment.hpp"
#include "src/client/render/vk_hiz.hpp"
#include "src/client/render/vk_pipeline.hpp"
#include "src/client/render/vk_water.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <vector>

namespace vk1 {

// One visible chunk-or-water surface into its pass's indirect batch. The pass
// index is the same one the walk's `water_pass` splits on: 0 opaque, 1 water.
// A full region is emitted and refilled first, so the only false returns are
// a missing params object, a slab with no device address, or a params slot
// past the region's ceiling. The indexed half's ceiling is enforced at the
// merge instead: a slice cannot know the other slices' pending counts.
// Params entries and plain commands are written straight into the mapped
// regions at atomically reserved slots -- every reserved slot's owner writes
// it before the walk joins, so no staging or reordering pass is needed. Pushes
// the slab buffer list into the params object's binding-1 array when the
// slab set moved. `slabs_` is small (a few dozen slab buffers), so the list
// handed over is rebuilt only on a serial change, never per surface.
void VulkanRenderDevice::sync_indirect_slabs() {
    if (indirect_ == nullptr || indirect_slabs_synced_ == slab_serial_) {
        return;
    }
    // The shader's array is declared at kSlabCapacity but this device may bind
    // fewer (`slab_capacity`); both the sync count and the per-surface check
    // below must use the bound, or a draw would name a slab the set does not
    // have and a sync over it would be refused wholesale.
    const uint32_t slab_capacity = indirect_->slab_capacity();
    if (slabs_.size() > slab_capacity) {
        // Past the slab array the extra slabs' surfaces cannot be named;
        // they are skipped by `indirect_append` below rather than misdrawn.
        std::fprintf(stderr,
                     "vulkan_v1: %zu slabs exceed the indirect array's %u; surfaces in "
                     "the overflow are not drawn\n",
                     slabs_.size(), slab_capacity);
    }
    std::vector<VkBuffer> buffers;
    buffers.reserve(slabs_.size());
    for (const Slab& slab : slabs_) {
        buffers.push_back(slab.buffer);
    }
    const uint32_t count = static_cast<uint32_t>(
        std::min<size_t>(buffers.size(), slab_capacity));
    indirect_->sync_slabs(buffers.data(), count);
    indirect_slabs_synced_ = slab_serial_;
}

bool VulkanRenderDevice::indirect_append(uint32_t pass, const DrawableSlot& drawable,
                                         const Surface& surface, uint32_t facing_mask,
                                         uint32_t dist_bucket, WalkScratch& scratch) {
    if (indirect_ == nullptr) {
        return false;
    }
    if (surface.slab >= slabs_.size()
        || surface.slab >= indirect_->slab_capacity()) {
        // Past the slab array the surface cannot be named; skipping it is the
        // missing-chunks failure mode, so it is counted, not silent.
        ++scratch.integrity_frame[0];
        ++scratch.integrity_events;
        return false;
    }
    // A bucketed surface's facing_tris sums to its triangle count; all zero means
    // it was never histogrammed (non-indexed, or no position stream) and draws
    // whole. The estimate the stat reports is what the mask would remove whether
    // or not `--face-cull` is on this run.
    // The facing-mask estimate and the run table in one pass over the seven
    // buckets: `bucketed` is only known once the sum lands, so the runs are
    // built speculatively and replaced by the whole-surface run when the
    // surface turns out unbucketed or the split is off.
    uint32_t run_first[kFacingBuckets];
    uint32_t run_count[kFacingBuckets];
    uint32_t run_facing[kFacingBuckets];
    uint32_t run_total = 0;
    uint32_t bucketed_tris = 0;
    uint32_t culled_tris = 0;
    uint32_t tri_cursor = 0;
    for (uint32_t b = 0; b < kFacingBuckets; ++b) {
        const uint32_t tris = surface.facing_tris[b];
        bucketed_tris += tris;
        if ((facing_mask & (1u << b)) == 0) {
            culled_tris += tris;
        }
        if (tris != 0) {
            if (facing_cull_enabled_ && (facing_mask & (1u << b)) != 0) {
                run_first[run_total] = tri_cursor * 3u;
                run_count[run_total] = tris * 3u;
                run_facing[run_total] = b;
                ++run_total;
            }
            tri_cursor += tris;
        }
    }
    const bool bucketed = bucketed_tris != 0;
    if (bucketed) {
        scratch.facing_frame[kFacingBuckets] += culled_tris;
    }
    // The runs this surface becomes: with the split on, one per visible
    // non-empty bucket; otherwise the whole index range as a single run. The
    // speculative table above is only valid when the split is actually on.
    const bool split = facing_cull_enabled_ && bucketed;
    const uint32_t visible = split ? facing_mask : kFacingAllMask;
    if (!split) {
        run_first[0] = 0;
        run_count[0] = surface.indexed ? surface.index_count : surface.vertex_count;
        // kFacingBuckets is the probe's "unsplit" slot: no per-bucket answer
        // exists for a surface that never got bucketed.
        run_facing[0] = kFacingBuckets;
        run_total = 1;
    }
    if (draw_tiny_) {
        // The diagnostic's one-three-index draw per surface, whatever the split.
        run_total = 1;
        run_first[0] = 0;
        run_count[0] = std::min<uint32_t>(3u, run_count[0]);
    }
    // The probe's per-run tags, packed facing | dist << 8 -- the same value the
    // indexed pending entry and the plain-command meta both carry. The
    // distance band is the drawable's, shared by all its runs.
    const uint32_t probe_dist = dist_bucket << 8;
    const bool hardware_indexed =
        surface.indexed && indexed_draws_ && pass == 0 && indirect_ != nullptr;
    // The regions are append-only for the frame: the command bytes a recorded
    // vkCmdDrawIndirect names are read by the GPU at execution, after the CPU
    // has finished recording, so emit never frees them for reuse. Slots are
    // reserved atomically because the parallel walk appends concurrently; a
    // surface that does not fit its region's ceiling is dropped, not drawn
    // wrong. The indexed region's ceiling is checked at the merge, where the
    // total pending count is known.
    const uint32_t slot =
        indirect_params_next_[pass].fetch_add(1, std::memory_order_relaxed);
    if (slot >= IndirectParams::kParamCapacity) {
        scratch.integrity_frame[1] += run_total;
        scratch.integrity_events += run_total;
        return false;
    }
    // The parameter block, 64 bytes, laid out exactly as the shader's
    // `struct PullDraw` in vertex_fetch.glslinc: the origin, the four streams'
    // word offsets inside the slab, and a uvec4 naming the slab, the index
    // range's word offset and the index size.
    uint8_t* entry = indirect_->params(pass)
                     + static_cast<std::size_t>(slot) * IndirectParams::kParamBytes;
    auto* origin = reinterpret_cast<float*>(entry);
    auto* stream = reinterpret_cast<uint32_t*>(entry + 16);
    auto* index = reinterpret_cast<uint32_t*>(entry + 32);
    for (int axis = 0; axis < 3; ++axis) {
        origin[axis] = drawable.origin[axis];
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
    if (hardware_indexed) {
        reinterpret_cast<uint32_t*>(entry + 48)[0] = 1;
    }
    // Every run shares this params entry through firstInstance; only the
    // command's range differs. For the pull path firstVertex is in INDEX units
    // on an indexed surface (the shader adds it to the index fetch) and vertex
    // units on a non-indexed one; for the hardware path firstIndex is index
    // units into the bound buffer.
    const uint32_t index_unit =
        surface.index_type == VK_INDEX_TYPE_UINT16 ? 2u : 4u;
    const uint32_t base_first_index = surface.indexed
        ? static_cast<uint32_t>(surface.index_offset / index_unit)
        : 0u;
    // The Hi-Z consult, per run on the opaque pass: the verdict key is the
    // same drawable_slot * kHizFacings + facing the walk listed, so a run the
    // pyramid proved invisible never reaches the command buffer. The gate is
    // the walk's own -- a frame that built no list must consult nothing, or a
    // stale verdict could cull geometry the pyramid never saw.
    const bool hiz_test = hiz_ != nullptr && hiz_occlusion_ && culling_enabled_
                          && cull_planes_valid_ && pass == 0u && !draw_tiny_;
    const uint32_t drawable_index =
        static_cast<uint32_t>(&drawable - drawables_.data());
    const uint32_t hiz_key_base =
        hiz_test ? drawable_index * kHizFacings : 0u;
    // A live forced-visible stamp means the walk found the drawable untestable
    // (frustum-culled, non-translation, or unbounded): every run draws, exactly
    // as the eight verdict writes it replaced used to say.
    const bool forced_visible =
        hiz_test && drawable_index < hiz_forced_.size()
        && hiz_forced_[drawable_index] > hiz_stamp_;
    bool emitted = false;
    uint32_t hiz_culled_mask = 0;
    for (uint32_t r = 0; r < run_total; ++r) {
        bool run_culled = false;
        if (hiz_test) {
            const uint32_t key = hiz_key_base + run_facing[r];
            // Hysteresis: the first occluded verdict only starts the streak --
            // the run draws that frame -- and the second consecutive one
            // culls. A visible verdict resets immediately, so re-showing
            // never waits.
            uint8_t& streak = hiz_streak_[key];
            if (forced_visible || !hiz_->occluded(key)) {
                streak = 0;
            } else {
                streak = streak < 2 ? static_cast<uint8_t>(streak + 1) : streak;
                run_culled = streak >= 2;
            }
        }
        if (run_culled) {
            ++scratch.hiz_culled_runs;
            hiz_culled_mask |= 1u << run_facing[r];
            continue;
        }
        const uint32_t probe_meta = run_facing[r] | probe_dist;
        if (hardware_indexed) {
            PendingIndexedDraw pending;
            pending.slab = surface.slab;
            pending.index_type = surface.index_type;
            pending.first_index = base_first_index + run_first[r];
            pending.index_count = run_count[r];
            pending.first_instance = slot;
            pending.probe_meta = probe_meta;
            scratch.indexed[pass].push_back(pending);
        } else {
            // One command slot per emitted run, reserved as it is written: a
            // culled run above leaves no gap, and the fetch's overshoot past
            // the region is clamped back by the merge -- every slot under the
            // cap was written by the thread that reserved it.
            const uint32_t ci =
                indirect_cmd_next_[pass].fetch_add(1, std::memory_order_relaxed);
            if (ci >= IndirectParams::kCommandCapacity) {
                ++scratch.integrity_frame[1];
                ++scratch.integrity_events;
                continue;
            }
            VkDrawIndirectCommand* command = indirect_->commands(pass) + ci;
            command->vertexCount = run_count[r];
            command->instanceCount = 1;
            command->firstVertex = run_first[r];
            command->firstInstance = slot;
            probe_meta_plain_[pass][ci] = probe_meta;
        }
        emitted = true;
        scratch.drawn_vertices += run_count[r];
        scratch.drawn_triangles += run_count[r] / 3;
        scratch.dist_tris[dist_bucket] += run_count[r] / 3;
        ++scratch.facing_frame[kFacingBuckets + 1];
    }
    // The facing histogram attributes the drawn triangles to their buckets:
    // visible buckets only, which is every bucket when the split is off.
    if (bucketed) {
        for (uint32_t b = 0; b < kFacingBuckets; ++b) {
            if ((visible & (1u << b)) != 0 && (hiz_culled_mask & (1u << b)) == 0) {
                scratch.facing_frame[b] += surface.facing_tris[b];
            }
        }
    }
    // False when every run was occlusion-culled: the surface recorded its
    // params entry but emitted no draw, so it is not a drawn surface.
    return emitted;
}

uint32_t VulkanRenderDevice::distance_bucket(const DrawableSlot& drawable) const {
    if (!eye_known_) {
        return kDistBuckets - 1;
    }
    const double dx = static_cast<double>(drawable.origin[0]) - eye_[0];
    const double dy = static_cast<double>(drawable.origin[1]) - eye_[1];
    const double dz = static_cast<double>(drawable.origin[2]) - eye_[2];
    const double dist_sq = dx * dx + dy * dy + dz * dz;
    // 256-block steps, squared edges: bucket = floor(dist / 256) capped at the
    // last bucket -- the same answer sqrt + divide gave, without either.
    static constexpr double kEdgeSq[kDistBuckets - 1] = {
        256.0 * 256.0, 512.0 * 512.0, 768.0 * 768.0,
        1024.0 * 1024.0, 1280.0 * 1280.0};
    uint32_t bucket = 0;
    while (bucket < kDistBuckets - 1 && dist_sq >= kEdgeSq[bucket]) {
        ++bucket;
    }
    return bucket;
}

// Issues the pass's accumulated draws. Plain commands go out as one
// vkCmdDrawIndirect; the indexed half is sorted by (slab, index type) first so
// each vkCmdDrawIndexedIndirect call can bind the one index buffer its draws
// share -- the slab IS the index buffer (slabs are created with
// VK_BUFFER_USAGE_INDEX_BUFFER_BIT and a surface's index range sits inside it).
// The pipeline, the three descriptor sets and nothing else: there are no vertex
// buffers to bind because the shader fetches through the parameter block.
void VulkanRenderDevice::indirect_emit(VkCommandBuffer cmd, uint32_t pass) {
    // The unemitted tail of the pass's plain commands: params entries are
    // monotonic for the frame and the indexed half has its own pending list.
    // The bytes stay in the region -- a recorded vkCmdDrawIndirect reads them
    // at execution, so the cursor only moves forward.
    const uint32_t first = indirect_cmd_emitted_[pass];
    const uint32_t next = indirect_cmd_next_[pass].load(std::memory_order_relaxed);
    const uint32_t count = next - first;
    indirect_cmd_emitted_[pass] = next;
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
        const VkDeviceSize base =
            indirect_->command_offset(pass) + first * sizeof(VkDrawIndirectCommand);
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
            const uint32_t meta = probe_meta_plain_[pass][first + i];
            probe_entries_.push_back(
                {indirect_->commands(pass)[first + i].vertexCount / 3,
                 meta & 0xFFu, meta >> 8});
        }
    } else {
        vkCmdDrawIndirect(cmd, indirect_->buffer(),
                          indirect_->command_offset(pass)
                              + first * sizeof(VkDrawIndirectCommand),
                          count, sizeof(VkDrawIndirectCommand));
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
    // The batch lands at the region's write cursor, which only moves forward:
    // a recorded vkCmdDrawIndexedIndirect reads these bytes at execution.
    const uint32_t written = indirect_indexed_written_[pass];
    VkDrawIndexedIndirectCommand* commands =
        indirect_->indexed_commands(pass) + written;
    for (size_t i = 0; i < pending.size(); ++i) {
        const PendingIndexedDraw& draw = pending[i];
        commands[i].indexCount = draw.index_count;
        commands[i].instanceCount = 1;
        commands[i].firstIndex = draw.first_index;
        commands[i].vertexOffset = 0;
        commands[i].firstInstance = draw.first_instance;
    }
    indirect_indexed_written_[pass] = written + static_cast<uint32_t>(pending.size());
    const bool probe = occlusion_probe_ && context_->occlusion_pool() != VK_NULL_HANDLE;
    const VkQueryPool pool = context_->occlusion_pool();
    const VkDeviceSize stride = sizeof(VkDrawIndexedIndirectCommand);
    const VkDeviceSize base =
        indirect_->indexed_command_offset(pass) + written * stride;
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
                const uint32_t meta = pending[i].probe_meta;
                probe_entries_.push_back(
                    {commands[i].indexCount / 3, meta & 0xFFu, meta >> 8});
            }
        } else {
            vkCmdDrawIndexedIndirect(cmd, indirect_->buffer(), base + run * stride,
                                     static_cast<uint32_t>(end - run), stride);
        }
        run = end;
    }
}
} // namespace vk1
