// The draw half of the Vulkan render device: `flush()`, which records every
// visible surface of every drawable -- the chunk and water ones as one
// `vkCmdDrawIndirect` per pass, the far field's with its own pipeline, push
// block and vertex buffers -- minus the surfaces whose box the camera's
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

#include "tools/vk/vk_lod_pipeline.hpp"
#include "tools/vk/vk_pipeline.hpp"
#include "tools/vk/vk_water.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

namespace vk1 {
namespace {

// out = a * b, all column-major: out[column * 4 + row]. Vendored here rather than
// included because the tree has no matrix type an engine-free tool may use and this
// is the only multiplication V1 needs -- the camera's projection and view arrive
// already multiplied by the scene driver.
void multiply(const float a[16], const float b[16], float out[16]) {
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a[k * 4 + row] * b[column * 4 + k];
            }
            out[column * 4 + row] = sum;
        }
    }
}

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
    std::memset(dist_tris_, 0, sizeof(dist_tris_));
    std::memset(occ_frame_, 0, sizeof(occ_frame_));
    std::memset(facing_frame_, 0, sizeof(facing_frame_));
    // A surface added since the last flush has bytes on no device yet. Draining the
    // batch first is what makes `add_surface` mean the same thing it did when each one
    // submitted and waited: by the time this frame records, the data is there.
    if (!flush_uploads()) {
        return;
    }
    if (!frame_open_ || frame_.cmd == VK_NULL_HANDLE) {
        return;
    }
    // The occlusion probe's read-back is one frame late: the results the context
    // just pulled belong to the draws `probe_tris_` recorded last flush. Zip them
    // into the running totals, then let this frame's emits refill the list. A
    // size mismatch means a frame boundary was missed; resync rather than pair
    // draws with the wrong results.
    if (occlusion_probe_ && !probe_tris_.empty()) {
        const std::vector<uint32_t>& results = context_->last_occlusion_results();
        if (results.size() == probe_tris_.size()) {
            for (size_t i = 0; i < results.size(); ++i) {
                const uint64_t tris = probe_tris_[i];
                ++occ_frame_[0];
                occ_frame_[2] += tris;
                occ_frame_[4] += results[i];
                if (results[i] == 0) {
                    ++occ_frame_[1];
                    occ_frame_[3] += tris;
                }
            }
        }
        probe_tris_.clear();
    }
    sync_indirect_slabs();
    const VkCommandBuffer cmd = frame_.cmd;

    // No pipeline is bound here. A frame can hold both of V1's -- the chunk one and the
    // far field's -- and the choice is the surface's material, which only
    // `record_drawable` knows. It binds on a CHANGE rather than per surface, so a frame
    // of chunk surfaces binds once; this is the state that makes that a compare.
    bound_layout_ = VK_NULL_HANDLE;
    // The params cursors are per frame: every surface's entry must outlive the
    // emits that reference it, so they reset here, not in indirect_emit. The
    // command cursors reset inside indirect_emit with the batch they close.
    indirect_params_next_[0] = 0;
    indirect_params_next_[1] = 0;
    indirect_cmd_next_[0] = 0;
    indirect_cmd_next_[1] = 0;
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
        // The box is outside, so every chunk surface this pass would test is culled. The
        // counters still count one per surface, as they always did. The far field ignores
        // the frustum, so a mesh holding one still needs the matrix and the loop below.
        bool far_field_draws = false;
        bool has_water_surface = false;
        uint32_t tested_here = 0;
        for (const Surface& surface : mesh.surfaces) {
            const bool far_field =
                lod_pipeline_ != nullptr && surface.material == lod_material_;
            const bool water = !far_field && water_pipeline_ != nullptr
                               && surface.material == water_material_;
            if (water) {
                has_water_surface = true;
            }
            if (water != water_pass) {
                continue;
            }
            if (far_field) {
                far_field_draws = true;
                continue;
            }
            ++tested_here;
        }
        if (!far_field_draws) {
            tested_surfaces_ += tested_here;
            culled_surfaces_ += tested_here;
            return has_water_surface;
        }
        // Fall through: a far-field tile in the same mesh draws, and the main loop below
        // recounts the chunk surfaces this pass skips.
    }

    // The model-view-projection is only the far field's now: the chunk and water shaders
    // take the frame's view-projection from the environment (set 1) and multiply it by
    // the bent world position themselves, so the per-draw push is the origin alone.
    // Computed on the first far-field surface of the drawable rather than per drawable.
    float model_view_projection[16];
    bool model_view_projection_ready = false;
    const VkDescriptorSet textures = textures_->descriptor_set();
    static_assert((render::kChunkStreamCount == 4) && (render::kLodStreamCount == 4),
                  "one buffer array serves both layouts below");

    bool has_water_surface = false;
    for (const Surface& surface : mesh.surfaces) {
        // Two pipelines, one per surface material. The chunk block is the origin alone
        // (16 bytes; the view-projection is the environment's); the far field's is the
        // mvp plus its clip disc, water layer and fog band (88 bytes), because V1 has
        // no uniform buffer to put those in and Vulkan guarantees only 128 bytes of
        // push constant.
        const bool far_field = lod_pipeline_ != nullptr && surface.material == lod_material_;
        // The water's material takes the chunk pipeline's layout with its own pipeline:
        // same sets, same push block, different blend and depth-draw state.
        const bool water = !far_field && water_pipeline_ != nullptr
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
        // The far field's tiles cover the whole horizon and are never tested, even when
        // their mesh carries a box. A culled drawable's chunk surfaces record their test
        // here (one per surface), then skip bind and draw.
        if (cullable && !far_field) {
            ++tested_surfaces_;
            if (!box_draws) {
                ++culled_surfaces_;
                continue;
            }
        }
        if (far_field) {
            // The far field is the only surface still drawn the old way: its own
            // pipeline, its 88-byte push (mvp plus clip disc, water layer and fog
            // band -- V1 has no uniform buffer for those and Vulkan guarantees
            // only 128 bytes of push constant), and its four vertex bindings into
            // the surface's slab range. It is a handful of tiles a frame, so the
            // per-draw cost it keeps is nothing next to the chunk path's.
            const VkPipelineLayout layout = lod_pipeline_->layout();
            const bool rebind = layout != bound_layout_;
            if (rebind) {
                bound_layout_ = layout;
                VkDescriptorSet sets[1] = {textures};
                if (textures != VK_NULL_HANDLE) {
                    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1,
                                            sets, 0, nullptr);
                }
                lod_pipeline_->bind(cmd);
            }
            if (!model_view_projection_ready) {
                multiply(view_projection_, drawable.transform, model_view_projection);
                model_view_projection_ready = true;
            }
            struct Push {
                float model_view_projection[16];
                LodDrawParams params;
            } push{};
            std::memcpy(push.model_view_projection, model_view_projection,
                        sizeof(push.model_view_projection));
            push.params = lod_params_;
            static_assert(sizeof(Push) == kLodPushBytes,
                          "the far field's push block is the size its pipeline declared");
            vkCmdPushConstants(cmd, layout,
                               VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                               static_cast<uint32_t>(sizeof(push)), &push);
            VkBuffer buffers[render::kChunkStreamCount];
            VkDeviceSize offsets[render::kChunkStreamCount];
            for (uint32_t i = 0; i < render::kChunkStreamCount; ++i) {
                buffers[i] = surface.buffer;
                offsets[i] = surface.stream_offsets[i];
            }
            vkCmdBindVertexBuffers(cmd, 0, render::kChunkStreamCount, buffers, offsets);
            if (surface.indexed) {
                vkCmdBindIndexBuffer(cmd, surface.buffer, surface.index_offset,
                                     surface.index_type);
                const uint32_t indices =
                    draw_tiny_ ? std::min<uint32_t>(3u, surface.index_count)
                               : surface.index_count;
                vkCmdDrawIndexed(cmd, indices, 1, 0, 0, 0);
                drawn_vertices_ += indices;
                drawn_triangles_ += indices / 3;
                dist_tris_[distance_bucket(drawable)] += indices / 3;
            } else {
                const uint32_t vertices =
                    draw_tiny_ ? std::min<uint32_t>(3u, surface.vertex_count)
                               : surface.vertex_count;
                vkCmdDraw(cmd, vertices, 1, 0, 0);
                drawn_vertices_ += vertices;
                drawn_triangles_ += vertices / 3;
                dist_tris_[distance_bucket(drawable)] += vertices / 3;
            }
            ++drawn_surfaces_;
        } else {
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
