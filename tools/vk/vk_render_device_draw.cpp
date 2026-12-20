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

#include "tools/vk/vk_render_device.hpp"

#include "tools/vk/vk_hiz.hpp"
#include "tools/vk/vk_pipeline.hpp"
#include "tools/vk/vk_water.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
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
    for (auto& meta : probe_meta_plain_) {
        meta.clear();
    }
    std::memset(facing_frame_, 0, sizeof(facing_frame_));
    std::memset(integrity_frame_, 0, sizeof(integrity_frame_));
    const auto cpu_start = std::chrono::steady_clock::now();
    const auto elapsed_ms = [&cpu_start](std::chrono::steady_clock::time_point from) {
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
    indirect_params_next_[0] = 0;
    indirect_params_next_[1] = 0;
    indirect_cmd_next_[0] = 0;
    indirect_cmd_next_[1] = 0;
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
        }
    }
    // One pass over the drawables: opaque surfaces record here and the water list is
    // filled from the same visit, so an empty frame and a water-only frame both cost one
    // walk. The water pass itself still runs after every opaque surface, back to front:
    // the game's water material is `blend_mix` with `depth_draw_always`
    // (`assets/shaders/voxel_shader_water.gdshader:2`), and V1 has no engine transparent
    // pass to sort it.
    std::vector<std::pair<const DrawableSlot*, const MeshSlot*>> water;
    for (const DrawableSlot& drawable : drawables_) {
        if (!drawable.live || !drawable.visible || !drawable.mesh.is_valid()) {
            continue;
        }
        const MeshSlot* mesh = find_mesh(drawable.mesh);
        if (mesh == nullptr || mesh->surfaces.empty()) {
            continue;
        }
        // The pyramid's input, per facing run rather than per drawable: each
        // non-empty bucket's mesh-space bound becomes one draw-list entry keyed
        // drawable_slot * kHizFacings + bucket, and the whole-mesh bound covers
        // bucket 7 -- the slot unbucketed surfaces consult. The consult side
        // (indirect_append) reads the same keys, so a listed entry and a
        // consulted verdict always name the same run. Anything not listed gets
        // a forced-visible verdict instead.
        //
        // The same frustum gate record_drawable applies below: a drawable whose
        // box is outside emits no runs, so its entries would spend pyramid
        // invocations on verdicts nothing ever consults -- and most of the live
        // table is outside the frustum at any moment. Its keys are still marked
        // visible, though: a stale "occluded" left behind would cull the runs
        // for the frame or two after the box re-enters view, a pop the pyramid
        // never actually proved.
        bool hiz_frustum = true;
        {
            const bool seam_box = drawable.has_bounds;
            if (seam_box || mesh->has_bounds) {
                const render::Bounds& box =
                    seam_box ? drawable.bounds : mesh->bounds;
                frustum::Aabb world_box{};
                for (int axis = 0; axis < 3; ++axis) {
                    world_box.center[axis] =
                        box.center[axis] + drawable.transform[12 + axis];
                    world_box.half_extents[axis] = box.half_extents[axis];
                }
                const bool visible = frustum::visible(cull_planes_, world_box);
                hiz_frustum = cull_fault_ ? !visible : visible;
            }
        }
        if (hiz_on && !draw_tiny_) {
            const uint32_t slot =
                static_cast<uint32_t>(&drawable - drawables_.data());
            const uint32_t key_base = slot * kHizFacings;
            // The bucket bounds are only valid under a pure translation: a
            // rotated or scaled transform would misplace every one of them,
            // so such a drawable is untestable rather than wrongly culled.
            // Identity basis, zero perspective row, w = 1; translation free.
            bool translation =
                drawable.transform[15] == 1.0f && drawable.transform[0] == 1.0f
                && drawable.transform[5] == 1.0f && drawable.transform[10] == 1.0f
                && drawable.transform[1] == 0.0f && drawable.transform[2] == 0.0f
                && drawable.transform[3] == 0.0f && drawable.transform[4] == 0.0f
                && drawable.transform[6] == 0.0f && drawable.transform[7] == 0.0f
                && drawable.transform[8] == 0.0f && drawable.transform[9] == 0.0f
                && drawable.transform[11] == 0.0f;
            if (!hiz_frustum || !translation
                || (!mesh->has_bounds && mesh->bucket_mask == 0)) {
                for (uint32_t f = 0; f < kHizFacings; ++f) {
                    hiz_->note_visible(key_base + f);
                }
            } else {
                for (uint32_t b = 0; b < kFacingBuckets; ++b) {
                    if ((mesh->bucket_mask & (1u << b)) == 0) {
                        continue;
                    }
                    float bmin[3];
                    float bmax[3];
                    for (int axis = 0; axis < 3; ++axis) {
                        bmin[axis] =
                            mesh->bucket_bounds[b][axis] + drawable.transform[12 + axis];
                        bmax[axis] =
                            mesh->bucket_bounds[b][3 + axis]
                            + drawable.transform[12 + axis];
                    }
                    hiz_->add_draw(bmin, bmax, key_base + b);
                }
                if (mesh->has_unbucketed || mesh->bucket_mask == 0) {
                    if (drawable.has_bounds || mesh->has_bounds) {
                        const render::Bounds& box =
                            drawable.has_bounds ? drawable.bounds : mesh->bounds;
                        float bmin[3];
                        float bmax[3];
                        for (int axis = 0; axis < 3; axis++) {
                            const float center =
                                box.center[axis] + drawable.transform[12 + axis];
                            const float extent = box.half_extents[axis];
                            bmin[axis] = center - extent;
                            bmax[axis] = center + extent;
                        }
                        hiz_->add_draw(bmin, bmax, key_base + kFacingBuckets);
                    } else {
                        hiz_->note_visible(key_base + kFacingBuckets);
                    }
                }
            }
        }
        if (record_drawable(cmd, drawable, *mesh, false)) {
            water.emplace_back(&drawable, mesh);
        }
    }
    // GPU-time marks inside the scene pass: the drawable loop above only records
    // far-field draws inline, so this interval is the far field (plus any upload
    // copies `flush_uploads` recorded); the two emits are the opaque and water
    // indirect draws. `scene:bodies` in vk_frame_passes closes the section.
    context_->record_gpu_pass("scene:far");
    indirect_emit(cmd, 0);
    context_->record_gpu_pass("scene:opaque");
    if (!water.empty()) {
        if (eye_known_) {
            std::stable_sort(water.begin(), water.end(),
                             [this](const auto& a, const auto& b) {
                                 const auto distance_sq = [this](const DrawableSlot& d) {
                                     const float dx = d.transform[12] - eye_[0];
                                     const float dy = d.transform[13] - eye_[1];
                                     const float dz = d.transform[14] - eye_[2];
                                     return dx * dx + dy * dy + dz * dz;
                                 };
                                 return distance_sq(*a.first) > distance_sq(*b.first);
                             });
        }
        for (const auto& entry : water) {
            record_drawable(cmd, *entry.first, *entry.second, true);
        }
    }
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

bool VulkanRenderDevice::record_drawable(VkCommandBuffer cmd, const DrawableSlot& drawable,
                                         const MeshSlot& mesh, bool water_pass) {
    // The box the cull test measures, in world space. The drawable's own when the seam
    // supplied one (`set_drawable_bounds`: the mesh's box grown for the world bend), else the
    // mesh's box; both are in the mesh's space, and the drawable's transform places them.
    // Every chunk transform in this tree is a pure translation (drawable_transform in
    // mesh_manager_internal.hpp), so the box moves and does not need re-orienting; a rotated
    // drawable would need its corners transformed, and none exists to get this wrong on.
    const bool seam_box = drawable.has_bounds;
    // Fail open: no camera installed yet means no culling, rather than six planes
    // extracted from the identity culling everything in the world.
    const bool cullable = culling_enabled_ && cull_planes_valid_ && (seam_box || mesh.has_bounds);
    frustum::Aabb world_box{};
    bool box_draws = true;
    if (cullable) {
        const render::Bounds& box = seam_box ? drawable.bounds : mesh.bounds;
        for (int axis = 0; axis < 3; ++axis) {
            world_box.center[axis] = box.center[axis] + drawable.transform[12 + axis];
            world_box.half_extents[axis] = box.half_extents[axis];
        }
        // Culled before the model-view-projection multiply: a box wholly outside the
        // frustum never needs its matrix, and one test per drawable replaces the test that
        // was formerly repeated once for each of the drawable's surfaces.
        const bool frustum_visible = frustum::visible(cull_planes_, world_box);
        // `cull_fault_` is the sweep's canary (`--cull-fault`): the test answers the
        // wrong way, so a frame drawn with it differs from the unculled one.
        box_draws = cull_fault_ ? !frustum_visible : frustum_visible;
    }
    if (cullable && !box_draws) {
        // The box is outside, so every surface this pass would test is culled. The
        // counters still count one per surface, as they always did.
        bool has_water_surface = false;
        uint32_t tested_here = 0;
        for (const Surface& surface : mesh.surfaces) {
            const bool water = water_pipeline_ != nullptr
                               && surface.material == water_material_;
            if (water) {
                has_water_surface = true;
            }
            if (water != water_pass) {
                continue;
            }
            ++tested_here;
        }
        tested_surfaces_ += tested_here;
        culled_surfaces_ += tested_here;
        return has_water_surface;
    }

    const VkDescriptorSet textures = textures_->descriptor_set();

    bool has_water_surface = false;
    for (const Surface& surface : mesh.surfaces) {
        // Two pipelines, one per surface material. The chunk block is the origin alone
        // (16 bytes; the view-projection is the environment's); the water's is the same
        // layout with its own pipeline: same sets, same push block, different blend and
        // depth-draw state.
        const bool water = water_pipeline_ != nullptr
                        && surface.material == water_material_;
        if (water) {
            has_water_surface = true;
        }
        // One blend state a pass: the opaque pass draws everything else and the water pass
        // draws only the water, after it (`flush`). Tested here, before the counters, so a
        // surface is counted once in the pass that draws it.
        if (water != water_pass) {
            continue;
        }
        // Counted, not culled: a mesh that never got a box shows whatever it has, so it
        // is drawn and is outside the tested/culled ratio that the summary prints.
        if (culling_enabled_ && !seam_box && !mesh.has_bounds) {
            ++unbounded_surfaces_;
        }
        // A culled drawable's surfaces record their test here (one per surface), then
        // skip bind and draw.
        if (cullable) {
            ++tested_surfaces_;
            if (!box_draws) {
                ++culled_surfaces_;
                continue;
            }
        }
        {
            // Chunk and water surfaces become one entry each in the pass's
            // indirect batch: the shader pulls the streams through the device
            // addresses in the parameter block, so nothing binds per surface.
            // The facing mask rides along for the stat and the `--face-cull`
            // split; the append decides which runs they become.
            const uint32_t mask = facing_mask(drawable, mesh, seam_box);
            if (indirect_append(cmd, water ? 1u : 0u, drawable, surface, mask)) {
                ++drawn_surfaces_;
            }
        }
    }
    return has_water_surface;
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
        const float center = box.center[axis] + drawable.transform[12 + axis];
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
