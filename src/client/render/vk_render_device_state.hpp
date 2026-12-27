#ifndef FARLANDS_VK_RENDER_DEVICE_STATE_HPP
#define FARLANDS_VK_RENDER_DEVICE_STATE_HPP

// -----------------------------------------------------------------------------
// The VulkanRenderDevice's per-device state, split out of vk_render_device.hpp
// at the file-size cap: every member the device's frame, upload, cull and probe
// paths accumulate into, moved verbatim. `VulkanRenderDevice` inherits this
// privately, so the member functions in vk_render_device_*.cpp name the same
// fields they always did; the three pointers its constructor initialises
// (`context_`, `pipeline_`, `textures_`) stay in the derived class because the
// constructor lives in vk_render_device.cpp.
// -----------------------------------------------------------------------------

#include "render/render_device.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_frustum.hpp"
#include "src/client/render/vk_indirect.hpp"
#include "src/client/render/vk_render_device_types.hpp"
#include "src/client/render/vk_walk_pool.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace vk1 {

class WaterPipeline;
class EnvironmentBuffer;

namespace detail {
class HizOcclusion;
} // namespace detail

class VulkanRenderDeviceState {
protected:
    // The layout of the pipeline bound by the last recorded surface of this flush, so
    // the bind and the descriptor-set bind happen when the pipeline CHANGES rather than
    // per surface. A frame is ~5,000 chunk surfaces wearing one material: binding the
    // same pipeline 5,000 times measured 2.41 -> 4.00 ms a frame (standing, back to
    // back at bfa9c6d and after), which is what this field exists to undo.
    VkPipelineLayout bound_layout_ = VK_NULL_HANDLE;
    // The frame environment's buffer (set 1 of the chunk and water layouts), kept as
    // the object rather than a set so the bind can pick this frame's slot.
    const EnvironmentBuffer* environment_buffer_ = nullptr;
    // The indirect draw's params+commands object (set 2 of the chunk and water
    // layouts). Null only before the scene driver installs it.
    IndirectParams* indirect_ = nullptr;
    // The Hi-Z occlusion pass (vk_hiz.hpp). Null before the scene driver
    // installs it; `hiz_occlusion_` is the `--nohiz` switch.
    detail::HizOcclusion* hiz_ = nullptr;
    bool hiz_occlusion_ = true;
    // Verdict keys are drawable_slot * kHizFacings + facing: seven bucket
    // slots plus the whole-mesh one unbucketed surfaces consult. The same
    // stride sizes the verdict region in ensure_capacity.
    static constexpr uint32_t kHizFacings = 8;
    uint32_t hiz_culled_runs_ = 0;
    // Hysteresis: consecutive occluded verdicts per key, capped at 2 -- a run
    // culls on the SECOND straight occluded answer, a visible one resets. Sized
    // to drawables * kHizFacings at ensure_capacity.
    std::vector<uint8_t> hiz_streak_;
    // Forced-visible stamp: untestable drawables mark their slot (hiz_stamp_+2)
    // instead of writing kHizFacings verdict keys per frame.
    std::vector<uint32_t> hiz_forced_; uint32_t hiz_stamp_ = 0;
    // Draws accumulated per pass this frame. The params and command cursors are
    // atomic because the parallel walk reserves slots concurrently; every
    // reserved slot's owner writes it before the walk's join. They reset here,
    // not in indirect_emit, which draws the `[emitted, next)` tail and never
    // rewrites it; the pending indexed list is the same tail in CPU form,
    // flushed at `indirect_indexed_written_`'s offset. A pass at its region
    // ceiling drops the remaining surfaces rather than corrupting recorded ones.
    std::atomic<uint32_t> indirect_params_next_[IndirectParams::kPassCount] = {0, 0};
    std::atomic<uint32_t> indirect_cmd_next_[IndirectParams::kPassCount] = {0, 0};
    uint32_t indirect_cmd_emitted_[IndirectParams::kPassCount] = {0, 0};
    uint32_t indirect_indexed_written_[IndirectParams::kPassCount] = {0, 0};
    static constexpr uint32_t kFacingAllMask = (1u << rd_detail::kFacingBuckets) - 1u;
    bool facing_cull_enabled_ = false;
    std::vector<rd_detail::PendingIndexedDraw> indirect_indexed_[IndirectParams::kPassCount];
    // False keeps every surface on the pull-index path (the shader fetches the
    // index itself); true routes indexed surfaces through real
    // vkCmdDrawIndexedIndirect calls so the vertex cache can reuse shading.
    bool indexed_draws_ = true;
    WaterPipeline* water_pipeline_ = nullptr;
    VoxelEngine::render::MaterialId water_material_ = VoxelEngine::render::kInvalidMaterial;
    // Where the frame is drawn from, for the water's back-to-front order. Not known until the
    // driver says so, and the list order stands in for it until then.
    float eye_[3] = {0.0f, 0.0f, 0.0f};
    bool eye_known_ = false;

    FrameTarget frame_{};
    bool frame_open_ = false;
    // Extracted from the view-projection the scene driver set, so the box test is six
    // dot products against prepare-time planes rather than a matrix per chunk.
    frustum::Planes cull_planes_{};
    // False until a view-projection has actually been installed. The identity the
    // matrix above starts as extracts six degenerate planes, and testing against
    // those culls the whole world -- measured: a run that ended before the scene
    // driver set its camera drew none of its 632 surfaces while the unculled run of
    // the same length drew 1,056. A cull that has no camera must fail open.
    bool cull_planes_valid_ = false;
    uint32_t tested_surfaces_ = 0;
    uint32_t culled_surfaces_ = 0;
    // Drawn without a test because the mesh has no box. Counted so a run can say what
    // its cull percentage does not cover: an unbounded chunk surface is silently drawn.
    uint32_t unbounded_surfaces_ = 0;
    bool culling_enabled_ = true;
    bool cull_fault_ = false;
    float view_projection_[16] = {1.0f, 0.0f, 0.0f, 0.0f,
                                  0.0f, 1.0f, 0.0f, 0.0f,
                                  0.0f, 0.0f, 1.0f, 0.0f,
                                  0.0f, 0.0f, 0.0f, 1.0f};

    std::vector<rd_detail::MeshSlot> meshes_;
    std::vector<rd_detail::DrawableSlot> drawables_;
    std::vector<const void*> materials_;
    // The upload batch: every staged surface's bytes in one host buffer, and the
    // copies that will move them. Appended per surface, drained by `flush_uploads`.
    // The staging arena: the block being filled is last, and the blocks that have landed and
    // can be filled again wait in `free_blocks_`.
    std::vector<rd_detail::StagingBlock> staging_blocks_;
    std::vector<rd_detail::StagingBlock> free_blocks_;
    std::vector<rd_detail::PendingCopy> pending_copies_;
    // A batch already submitted, its staging blocks and destination list kept
    // alive until the fence signals; the reusable slot is `upload_objects_`.
    // A surface range whose owner was destroyed while a submitted command buffer
    // could still name it. One list per frame slot: a range goes to the slot that
    // was recording when it retired, and `begin_frame` frees that slot's list once
    // the slot's fence has signalled -- two submissions later, which is the first
    // point every buffer that could name the range is complete. Freeing it at
    // destroy time was the validation layer's "buffer still in use by
    // VkCommandBuffer" during streaming.
    std::vector<rd_detail::Slab> slabs_;
    // Bumped whenever a slab is created or the whole set is destroyed; flush
    // compares it against `indirect_slabs_synced_` to know the descriptor set's
    // slab array is stale and rewrites it (`sync_indirect_slabs`).
    uint32_t slab_serial_ = 0;
    uint32_t indirect_slabs_synced_ = UINT32_MAX;
    std::vector<rd_detail::RetiredRange> retired_ranges_[Context::kFrameSlots];
    std::vector<rd_detail::InFlight> in_flight_;
    std::vector<rd_detail::UploadObjects> upload_objects_;
    uint32_t failed_uploads_ = 0;
    uint32_t skipped_surfaces_ = 0;
    uint32_t drawn_surfaces_ = 0;
    uint32_t drawn_vertices_ = 0;
    uint32_t drawn_triangles_ = 0;
    bool draw_tiny_ = false;
    // Occlusion probe state: `probe_entries_` is this frame's queried draws in
    // emit order with their facing/dist tags, zipped next flush against the
    // results the context read back; `occ_frame_` is the most recently zipped
    // frame's totals, five uint64s in FrameGeometry's order (draws, occluded
    // draws, tris, occluded tris, samples). The breakdown histograms answer
    // "which runs does a Hi-Z cull actually remove": per facing slot
    // (0-6 buckets, 7 unsplit) and per distance band, {tris, occluded tris}.
    struct OccProbeEntry {
        uint32_t tris;
        uint32_t facing;  // 0-6 bucket, kFacingBuckets = unsplit/whole
        uint32_t dist;    // distance_bucket
    };
    bool occlusion_probe_ = false;
    std::vector<OccProbeEntry> probe_entries_;
    // Plain (non-indexed) commands carry no PendingIndexedDraw to hold the
    // tags, so they get a meta per command index in the region, packed the
    // same way: facing | dist << 8. Sized to the command region once and
    // indexed directly -- the parallel walk's atomic cursor IS the index, so
    // there is no push order to keep.
    std::vector<uint32_t> probe_meta_plain_[IndirectParams::kPassCount];
    uint64_t occ_frame_[5] = {};
    // Distance histogram of drawn triangles, six buckets of 256 blocks out to the
    // far render distance and one tail; the LOD question is how much of the frame's
    // geometry sits far enough out that a coarser tier could carry it.
    static constexpr uint32_t kDistBuckets = rd_detail::kDistBuckets;
    static constexpr uint32_t kOccFacingSlots = rd_detail::kFacingBuckets + 1;
    uint64_t occ_facing_frame_[kOccFacingSlots][2] = {};
    uint64_t occ_dist_frame_[kDistBuckets][2] = {};
    uint64_t dist_tris_[kDistBuckets] = {};
    // The facing experiment's per-frame totals, handed to FrameGeometry as one
    // array: [0..6] drawn triangles per facing bucket, [7] the triangles the
    // camera mask would have removed (the estimate, drawn or not), [8] the
    // indirect commands the pass actually emitted (surfaces split into runs).
    uint64_t facing_frame_[rd_detail::kFacingBuckets + 2] = {};
    // `flush()`'s own CPU cost, split at the upload drain: `flush_upload_ms_` is
    // `flush_uploads()` (staging copies and their submits), `flush_record_ms_` is
    // the drawable walk -- frustum test, facing mask, indirect append -- plus the
    // two emits and the allocation flush. The unmeasured wall-minus-GPU gap lives
    // somewhere in here, so both halves are reported per frame.
    double flush_upload_ms_ = 0.0;
    double flush_record_ms_ = 0.0;
    // This flush's dropped draws, two uint64s in FrameGeometry's order:
    // [0] surfaces skipped because their slab is past the shader's array or the
    // slab list, [1] commands dropped because a region's capacity ran out.
    // `integrity_events_` counts every drop for the session so a strict run can
    // fail on a total rather than on one frame's snapshot.
    uint64_t integrity_frame_[2] = {};
    uint64_t integrity_events_ = 0;
    // The cull walk's slice pool (vk_walk_pool.hpp), made on the first flush;
    // null only before then, slices and scratches live in flush's stack.
    std::unique_ptr<detail::CullWalkPool> walk_pool_;
    // cull_order_ (refresh_hot): live+visible+mesh-bound slot indices; cleared
    // entries are tombstones until flush compacts them (cull_tombstones_).
    // cull_hot_ parallels it: rebuilt when cull_hot_dirty_ or its length moved.
    std::vector<uint32_t> cull_order_; uint32_t cull_tombstones_ = 0;
    std::vector<rd_detail::CullHot> cull_hot_; bool cull_hot_dirty_ = true;
    // --walk-threads/walk_profile overrides; walk_run_ms_ is the walk's wall ms.
    int walk_threads_ = 0; bool walk_profile_ = false;
    double walk_run_ms_ = 0.0; uint64_t walk_prof_[6] = {};
};

} // namespace vk1

#endif // FARLANDS_VK_RENDER_DEVICE_STATE_HPP
