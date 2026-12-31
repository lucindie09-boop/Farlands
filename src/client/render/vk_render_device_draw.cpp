// The draw half of the Vulkan render device: `flush()`, which records every
// visible surface of every drawable -- the chunk and water ones as one
// `vkCmdDrawIndirect` per pass -- minus the surfaces whose box the camera's
// frustum does not touch.
//
// The chunk and water surfaces carry no vertex or index buffer binding at all:
// their packed slab ranges are handed to the vertex shader as device addresses
// in the per-draw parameter block (vk_indirect.hpp, set 2), and the shader
// pulls each vertex's four streams itself. What the CPU still decides per
// surface is the draw's size and its origin; everything else is data the GPU
// already has.
//
// Frustum culling is per chunk surface and uses the box the seam already carried
// (`set_mesh_bounds`) and the planes extracted from the frame's own view-projection.
// Nothing sorts, batches or occludes: the interface still has no view of its own, and
// this is the one cull a device can do with what it already receives. What this file
// DOES have to get right is the frozen half of the contract: the push constant is the
// drawable's world translation as one vec4 (the view-projection is the environment's,
// set 1), and the pipeline's four vertex bindings are the surface's four stream offsets.

#include "src/client/render/vk_render_device.hpp"

#include "src/client/render/vk_hiz.hpp"
#include "src/client/render/vk_pipeline.hpp"
#include "src/client/render/vk_water.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>
#include <utility>
#include <vector>

namespace vk1 {
namespace {

} // namespace

void VulkanRenderDevice::flush() {
    // The counters describe the flush that is about to run, so they are cleared
    // here rather than in begin_frame (which lives in vk_render_device.cpp): the
    // driver reads them right after flush, and flush is once per frame.
    drawn_surfaces_ = 0;
    drawn_vertices_ = 0;
    drawn_triangles_ = 0;
    tested_surfaces_ = 0;
    culled_surfaces_ = 0;
    unbounded_surfaces_ = 0;
    hiz_culled_runs_ = 0;
    std::memset(dist_tris_, 0, sizeof(dist_tris_));
    std::memset(occ_frame_, 0, sizeof(occ_frame_));
    std::memset(occ_facing_frame_, 0, sizeof(occ_facing_frame_));
    std::memset(occ_dist_frame_, 0, sizeof(occ_dist_frame_));
    // The plain-command probe metas are indexed by command slot, not pushed:
    // the parallel walk's atomic cursor IS the index, so the array is sized to
    // the region once and each owner writes its own slot. Stale entries past
    // the emitted count are never read.
    for (auto& meta : probe_meta_plain_) {
        if (meta.size() < IndirectParams::kCommandCapacity) {
            meta.resize(IndirectParams::kCommandCapacity);
        }
    }
    std::memset(facing_frame_, 0, sizeof(facing_frame_));
    std::memset(integrity_frame_, 0, sizeof(integrity_frame_));
    std::memset(walk_prof_, 0, sizeof(walk_prof_));
    walk_run_ms_ = 0.0;
    const auto cpu_start = std::chrono::steady_clock::now();
    const auto elapsed_ms = [](std::chrono::steady_clock::time_point from) {
        return std::chrono::duration<double, std::milli>(
                   std::chrono::steady_clock::now() - from)
            .count();
    };
    // A surface added since the last flush has bytes on no device yet. Draining the
    // batch first is what makes `add_surface` mean the same thing it did when each one
    // submitted and waited: by the time this frame records, the data is there.
    if (!flush_uploads()) {
        flush_upload_ms_ = elapsed_ms(cpu_start);
        flush_record_ms_ = 0.0;
        return;
    }
    const auto record_start = std::chrono::steady_clock::now();
    flush_upload_ms_ = elapsed_ms(cpu_start);
    if (!frame_open_ || frame_.cmd == VK_NULL_HANDLE) {
        flush_record_ms_ = elapsed_ms(record_start);
        return;
    }
    // The occlusion probe's read-back is one frame late: the results the context
    // just pulled belong to the draws `probe_entries_` recorded last flush. Zip them
    // into the running totals, then let this frame's emits refill the list. A
    // size mismatch means a frame boundary was missed; resync rather than pair
    // draws with the wrong results.
    if (occlusion_probe_ && !probe_entries_.empty()) {
        const std::vector<uint32_t>& results = context_->last_occlusion_results();
        if (results.size() == probe_entries_.size()) {
            for (size_t i = 0; i < results.size(); ++i) {
                const OccProbeEntry& entry = probe_entries_[i];
                const uint64_t tris = entry.tris;
                ++occ_frame_[0];
                occ_frame_[2] += tris;
                occ_frame_[4] += results[i];
                occ_facing_frame_[entry.facing][0] += tris;
                occ_dist_frame_[entry.dist][0] += tris;
                if (results[i] == 0) {
                    ++occ_frame_[1];
                    occ_frame_[3] += tris;
                    occ_facing_frame_[entry.facing][1] += tris;
                    occ_dist_frame_[entry.dist][1] += tris;
                }
            }
        }
        probe_entries_.clear();
    }
    sync_indirect_slabs();
    const VkCommandBuffer cmd = frame_.cmd;

    // No pipeline is bound here. A frame can hold both of V1's -- the chunk one and the
    // far field's -- and the choice is the surface's material, which only
    // `record_drawable` knows. It binds on a CHANGE rather than per surface, so a frame
    // of chunk surfaces binds once; this is the state that makes that a compare.
    bound_layout_ = VK_NULL_HANDLE;
    // The cursors are per frame and append-only: params entries and command
    // bytes must outlive the emits that reference them, so they reset here, not
    // in indirect_emit.
    indirect_params_next_[0].store(0, std::memory_order_relaxed);
    indirect_params_next_[1].store(0, std::memory_order_relaxed);
    indirect_cmd_next_[0].store(0, std::memory_order_relaxed);
    indirect_cmd_next_[1].store(0, std::memory_order_relaxed);
    indirect_cmd_emitted_[0] = 0;
    indirect_cmd_emitted_[1] = 0;
    indirect_indexed_written_[0] = 0;
    indirect_indexed_written_[1] = 0;
    // The Hi-Z list for this frame's slot: begin_frame always runs so a frame
    // that builds no list records no dispatches, and the capacity grow is the
    // rare path the drawable table's high-water mark forces. The pass itself
    // only runs when culling does -- an uncalled frame (`--shot-alt`) must
    // draw everything the camera would have.
    const bool hiz_on = hiz_ != nullptr && hiz_occlusion_ && culling_enabled_
                        && cull_planes_valid_;
    if (hiz_ != nullptr) {
        hiz_->begin_frame(context_->frame_slot());
        if (hiz_on) {
            // The buffers are keyed drawable_slot * kHizFacings + facing, so
            // the capacity argument is keys, not drawables. The streak table
            // shares the key space and only ever grows with it.
            const uint32_t keys =
                static_cast<uint32_t>(drawables_.size()) * kHizFacings;
            hiz_->ensure_capacity(*context_, keys);
            if (hiz_streak_.size() < keys) {
                hiz_streak_.resize(keys, 0);
            }
            if (hiz_forced_.size() < drawables_.size()) {
                hiz_forced_.resize(drawables_.size(), 0);
            }
            ++hiz_stamp_;
        }
    }
    // One pass over the drawables, split into slices the pool walks
    // concurrently: opaque surfaces record here and the water list is filled
    // from the same visit, so an empty frame and a water-only frame both cost
    // one walk. Each slice emits into its own WalkScratch -- counters, pending
    // indexed draws, water items -- and the merges below fold them back in
    // slice order, so the recorded draws are the same set the serial walk
    // produced; only the slot order inside the append-only regions differs,
    // which the depth test makes moot. The water pass itself still runs after
    // every opaque surface, back to front, blended: there is no transparent
    // sort, so back-to-front is what keeps the blend order right.
    if (walk_pool_ == nullptr) {
        // N is the total width including this thread, so N - 1 workers; 1 or
        // less is the serial walk. No auto-detect: on the measured machine the
        // stream pool already saturates every core, and walk workers just
        // queued behind it -- the split only pays where cores are spare.
        const uint32_t workers = walk_threads_ > 1
                                     ? static_cast<uint32_t>(walk_threads_) - 1
                                     : 0;
        walk_pool_ = std::make_unique<detail::CullWalkPool>(workers);
    }
    // Four slices per participant keeps the atomic ticket busy without making
    // a slice too fine to amortize; the count is fixed so scratches index it
    // directly.
    constexpr uint32_t kWalkSlices = 32;
    // Tombstones past a quarter of the list cost more to skip than a compact
    // pass over ~4K indices; below that the lazy clear is cheaper.
    if (static_cast<size_t>(cull_tombstones_) * 4u > cull_order_.size() &&
        !cull_order_.empty()) {
        cull_order_.erase(
            std::remove_if(cull_order_.begin(), cull_order_.end(),
                           [this](uint32_t i) {
                               DrawableSlot& slot = drawables_[i];
                               if (!slot.hot) slot.listed = false;
                               return !slot.hot;
                           }),
            cull_order_.end());
        cull_tombstones_ = 0;
    }
    // The hot records parallel cull_order_: rebuild when a mutation flagged
    // them or the order's length moved (append or compaction) since the last
    // build. Settled frames skip this entirely.
    if (cull_hot_dirty_ || cull_hot_.size() != cull_order_.size()) {
        rebuild_cull_hot();
    }
    const uint32_t drawable_count = static_cast<uint32_t>(cull_order_.size());
    std::vector<WalkScratch> scratches(kWalkSlices);
    for (WalkScratch& scratch : scratches) {
        for (auto& pending : scratch.indexed) {
            pending.reserve(96);
        }
        scratch.water.reserve(16);
    }
    const auto walk_start = std::chrono::steady_clock::now();
    walk_pool_->run(kWalkSlices, [&](uint32_t slice) {
        const uint32_t begin = slice * drawable_count / kWalkSlices;
        const uint32_t end = (slice + 1) * drawable_count / kWalkSlices;
        walk_drawable_range(begin, end, scratches[slice], hiz_on);
    });
    walk_run_ms_ = std::chrono::duration<double, std::milli>(
                       std::chrono::steady_clock::now() - walk_start)
                       .count();
    if (walk_profile_) {
        static uint32_t prof_frames = 0;
        if ((++prof_frames % 120) == 0) {
            std::fprintf(stderr, "[walkprof] drawable slots %zu\n",
                         drawables_.size());
        }
    }
    for (WalkScratch& scratch : scratches) {
        merge_walk_scratch(scratch);
    }
    // GPU-time marks inside the scene pass: the drawable loop above only records
    // far-field draws inline, so this interval is the far field (plus any upload
    // copies `flush_uploads` recorded); the two emits are the opaque and water
    // indirect draws. `scene:bodies` in vk_frame_passes closes the section.
    context_->record_gpu_pass("scene:far");
    indirect_emit(cmd, 0);
    context_->record_gpu_pass("scene:opaque");
    // The water list is the slices' items concatenated in slice order -- the
    // same drawable order the serial walk collected -- then the same stable
    // back-to-front sort, then the same per-drawable plan into pass 1.
    WalkScratch water_scratch;
    size_t water_count = 0;
    for (const WalkScratch& scratch : scratches) {
        water_count += scratch.water.size();
    }
    if (water_count != 0) {
        std::vector<WalkScratch::WaterItem> water;
        water.reserve(water_count);
        for (WalkScratch& scratch : scratches) {
            water.insert(water.end(), scratch.water.begin(), scratch.water.end());
        }
        if (eye_known_) {
            std::stable_sort(water.begin(), water.end(),
                             [this](const WalkScratch::WaterItem& a,
                                    const WalkScratch::WaterItem& b) {
                                 const auto distance_sq = [this](const DrawableSlot& d) {
                                     const float dx = d.origin[0] - eye_[0];
                                     const float dy = d.origin[1] - eye_[1];
                                     const float dz = d.origin[2] - eye_[2];
                                     return dx * dx + dy * dy + dz * dz;
                                 };
                                 return distance_sq(*a.drawable) > distance_sq(*b.drawable);
                             });
        }
        for (const WalkScratch::WaterItem& item : water) {
            plan_drawable(*item.drawable, *item.mesh, true, item.facing_mask,
                          item.dist_bucket, item.box_draws, water_scratch);
        }
    }
    merge_walk_scratch(water_scratch);
    indirect_emit(cmd, 1);
    context_->record_gpu_pass("scene:water");
    // The draws were written through the persistent mapping while the command
    // buffer was recorded; the GPU reads them at submit, so the bytes have to
    // be visible to it once, here, after the last write of the frame.
    if (indirect_ != nullptr) {
        vmaFlushAllocation(context_->allocator(), indirect_->allocation(), 0,
                           VK_WHOLE_SIZE);
    }
    flush_record_ms_ = elapsed_ms(record_start);
}

// The camera's relation to the drawable's box, per axis: a camera at or beyond
// the box's max sees only the faces pointing that way, so the opposite-facing
// buckets are back-facing for the whole box. Bits clear mean "definitely not
// visible"; "other" is never cleared. No eye or no box fails open to all-drawn,
// the same rule the frustum test follows.
uint32_t VulkanRenderDevice::facing_mask(const DrawableSlot& drawable,
                                         const MeshSlot& mesh, bool seam_box) const {
    uint32_t mask = kFacingAllMask;
    if (!eye_known_ || (!seam_box && !mesh.has_bounds)) {
        return mask;
    }
    const render::Bounds& box = seam_box ? drawable.bounds : mesh.bounds;
    for (uint32_t axis = 0; axis < 3; ++axis) {
        const float center = box.center[axis] + drawable.origin[axis];
        const float extent = box.half_extents[axis];
        if (eye_[axis] >= center + extent) {
            mask &= ~(1u << (axis * 2u + 1u));  // -axis faces point away
        }
        if (eye_[axis] <= center - extent) {
            mask &= ~(1u << (axis * 2u));  // +axis faces point away
        }
    }
    return mask;
}

} // namespace vk1
