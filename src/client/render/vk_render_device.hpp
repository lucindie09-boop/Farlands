#ifndef FARLANDS_VK_RENDER_DEVICE_HPP
#define FARLANDS_VK_RENDER_DEVICE_HPP

// -----------------------------------------------------------------------------
// A `render::RenderDevice` over the Vulkan context.
//
// This is the whole point of V1: the chunk path already draws through this
// interface (src/render/render_device.hpp), so a second implementation is
// evidence about the seam rather than a bespoke demo. The handles are the
// interface's handles; the streams are the interface's four streams; nothing
// here knows what a chunk is.
//
// The two extra entry points are what a Vulkan backend needs beyond the
// interface: which command buffer to record into, and the camera. The device's
// data members live in vk_render_device_state.hpp, the private base below.
// -----------------------------------------------------------------------------

#include "render/render_device.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_frustum.hpp"
#include "src/client/render/vk_indirect.hpp"
#include "src/client/render/vk_render_device_state.hpp"
#include "src/client/render/vk_render_device_types.hpp"
#include "src/client/render/vk_walk_pool.hpp"

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <vector>

namespace vk1 {

class WaterPipeline;
class IndirectParams;
class EnvironmentBuffer;

namespace detail {
class HizOcclusion;
} // namespace detail

// The engine's render seam lives in VoxelEngine::render; the alias keeps the
// `render::` spellings in this file the same ones the engine's own code uses.
namespace render = VoxelEngine::render;

class ChunkPipeline;
class TextureArray;

class VulkanRenderDevice final : public render::RenderDevice,
                                 private VulkanRenderDeviceState {
public:
    VulkanRenderDevice(Context& context, ChunkPipeline& pipeline,
                       TextureArray& textures);
    ~VulkanRenderDevice() override;

    // Installs (or clears) the water pipeline and registers its material: a surface
    // wearing the returned id is recorded with that pipeline instead of the chunk one.
    // Calling it twice is a lookup.
    void set_water_pipeline(WaterPipeline* water_pipeline);
    // Keeps every pipeline this device draws with valid after the scene pass is rebuilt (an
    // MSAA change; a resize does not rebuild it). The chunk and water pipelines both
    // name that pass, so they both follow it; the frame's pass list calls this once a frame,
    // before anything is drawn.
    void sync_scene_pass(VkRenderPass pass, uint64_t generation);
    [[nodiscard]] render::MaterialId water_material() const { return water_material_; }
    // What a caller needs to build a sibling pipeline beside the chunk one:
    // the device's context and the texture array's layout, which is set 0 of
    // both pipelines.
    [[nodiscard]] Context& context() const { return *context_; }
    [[nodiscard]] VkDescriptorSetLayout texture_layout() const;

    // Where to record this frame, from Context::begin_frame. The render pass is
    // already open: this device records draws into `cmd` and nothing else.
    void begin_frame(const FrameTarget& target);
    // Column-major model-view-projection for the drawables of this frame. The
    // scene driver sets it once per frame; nothing else supplies it.
    void set_view_projection(const float view_projection[16]);
    // The eye, for the one order a device can get right on its own: the water's material
    // blends, so water is drawn after every opaque surface and back to front. There is
    // no transparent pass to hand that order to here; the device sorts it itself.
    void set_eye_position(float x, float y, float z);

    // The render::RenderDevice surface.
    render::MeshHandle create_mesh() override;
    render::DrawableHandle create_drawable() override;
    void destroy_mesh(render::MeshHandle mesh) override;
    void destroy_drawable(render::DrawableHandle drawable) override;
    render::MaterialId register_material(const void* backend_material) override;
    uint32_t add_surface(render::MeshHandle mesh, const render::SurfaceView& surface) override;
    void set_surface_material(render::MeshHandle mesh, uint32_t surface,
                              render::MaterialId material) override;
    void set_mesh_bounds(render::MeshHandle mesh, const render::Bounds& bounds) override;
    uint32_t surface_count(render::MeshHandle mesh) const override;
    void clear_mesh(render::MeshHandle mesh) override;
    void set_drawable_mesh(render::DrawableHandle drawable, render::MeshHandle mesh) override;
    void set_drawable_visible(render::DrawableHandle drawable, bool visible) override;
    void set_drawable_transform(render::DrawableHandle drawable,
                               const float transform[16]) override;
    void set_drawable_bounds(render::DrawableHandle drawable, const render::Bounds& bounds) override;
    void set_drawable_cast_shadows(render::DrawableHandle drawable, bool cast) override;
    void flush() override;

    // Not part of the interface: the leak check the parent asked for. True when
    // every mesh and drawable the caller created has been destroyed, which is what
    // a shutdown log line wants to know and what a test would assert.
    bool no_live_handles() const;
    // Surfaces refused because their layout is not the one the pipeline was built
    // for. A non-zero count means the driver offered this device something it
    // cannot draw, which is worth printing rather than hiding.
    uint32_t skipped_surfaces() const { return skipped_surfaces_; }
    // Batches that failed to reach the GPU. Non-zero means those surfaces' buffers hold
    // nothing, which is worth a line in the driver's summary rather than silence.
    uint32_t failed_uploads() const { return failed_uploads_; }
    // Draws recorded in the frame that was last flushed: one per surface, so the
    // driver can print the number the GPU was actually asked for.
    uint32_t drawn_surfaces() const { return drawn_surfaces_; }
    // Vertices and triangles the last flush asked the GPU for, so a frame's cost can
    // be read against the geometry it was given rather than against the draw count
    // alone.
    uint32_t drawn_vertices() const { return drawn_vertices_; }
    uint32_t drawn_triangles() const { return drawn_triangles_; }
    // Chunk surfaces the frustum test passed to the driver, and the ones it skipped:
    // surfaces with no bounds set are not counted at all.
    uint32_t tested_surfaces() const { return tested_surfaces_; }
    uint32_t culled_surfaces() const { return culled_surfaces_; }
    // Drawn without a test because their mesh never got a box: what the ratio above
    // does not cover.
    uint32_t unbounded_surfaces() const { return unbounded_surfaces_; }
    // The last flush's drawn triangles by eye distance, kDistBuckets of 256 blocks
    // each: index i covers [i*256, (i+1)*256) blocks and the last bucket is the tail.
    [[nodiscard]] const uint64_t* distance_triangles() const { return dist_tris_; }
    // Off draws everything the drawables reference, which is what makes a culled run
    // and an unculled one a pair measuring the same frame.
    void set_culling_enabled(bool on) { culling_enabled_ = on; }
    // `--cull-fault`: the cull test answers the wrong way, dropping what the camera sees.
    // Off is the shipped behaviour. It exists so `tools/v1_cull_sweep.py --self-test`
    // has a real fault to find, rather than trusting a zero it cannot explain.
    void set_cull_fault(bool on) { cull_fault_ = on; }
    // The frame environment's buffer, whose per-slot descriptor sets (set 1) are
    // bound beside the texture array at the slot `Context::frame_slot()` names.
    // Null before a caller installs one, and the bind then leaves that index alone.
    void set_environment_buffer(const EnvironmentBuffer* buffer) {
        environment_buffer_ = buffer;
    }
    // The indirect draw's parameter buffer and command regions (vk_indirect.hpp),
    // installed by the scene driver beside the pipelines it feeds set 2 of. Without
    // it the chunk and water surfaces have no draw path at all: there is no CPU
    // fallback left to push an origin through.
    void set_indirect_params(IndirectParams* params) { indirect_ = params; }
    // The Hi-Z occlusion pass (vk_hiz.hpp), installed beside the indirect
    // params: it proves drawables invisible against the depth pyramid and the
    // walk skips their surfaces. `--nohiz` leaves it installed but inert.
    void set_hiz(detail::HizOcclusion* hiz) { hiz_ = hiz; }
    void set_hiz_occlusion(bool on) { hiz_occlusion_ = on; }
    // `--walk-threads N`: pool width incl. frame thread; 1 = serial walk. The
    // parallel split measured a wash where the stream pool owns every core.
    void set_walk_threads(int n) { walk_threads_ = n; }
    void set_walk_profile(bool on) { walk_profile_ = on; }  // --walk-profile
    void refresh_hot(uint32_t index);  // cull_order_ membership at slot mutations
    void rebuild_cull_hot();           // CullHot array from cull_order_ + slots
    // Recorded by the frame driver after the scene pass closes: the pyramid
    // build and the visibility dispatches, into the same command buffer.
    void record_hiz(VkCommandBuffer cmd);
    [[nodiscard]] uint32_t hiz_culled_runs() const { return hiz_culled_runs_; }
    [[nodiscard]] uint32_t hiz_frame_entries() const;
    [[nodiscard]] bool culling_enabled() const { return culling_enabled_; }
    // Record three indices per surface instead of its geometry: the same draw calls
    // with almost nothing to rasterise. A run with this on and a run with it off
    // differ only in triangles, which is what separates draw-call cost from
    // geometry cost.
    void set_draw_tiny(bool tiny) { draw_tiny_ = tiny; }
    // `--occlusion`: wrap every indirect draw in an occlusion query (the context
    // must have been asked for the pool too).
    void set_occlusion_probe(bool on) { occlusion_probe_ = on; }
    void set_indexed_draws(bool on) { indexed_draws_ = on; }
    // On by default (`--no-face-cull` is the A/B): split each surface's draw
    // into its cardinal-facing runs and skip the runs the camera makes
    // back-facing. Off leaves every surface one draw and uploads unbucketed.
    void set_facing_cull(bool on) { facing_cull_enabled_ = on; }
    // The last zipped frame's probe totals and this frame's distance histogram,
    // for FrameStats::add -- nullptr fields mean "not measured", not zero.
    [[nodiscard]] FrameGeometry frame_geometry() const {
        return {dist_tris_, occ_frame_, facing_frame_, flush_upload_ms_, flush_record_ms_,
                walk_run_ms_, walk_prof_, integrity_frame_, hiz_culled_runs_, hiz_frame_entries(),
                &occ_facing_frame_[0][0], &occ_dist_frame_[0][0]};
    }
    // Surfaces and commands the indirect path has dropped this session: past the
    // slab array's capacity or a command region's ceiling. Both used to fail
    // silently -- missing chunks and stretched draws were the symptom. Strict
    // validation fails the run on any non-zero count.
    [[nodiscard]] uint64_t integrity_drops() const { return integrity_events_; }

    // Move every staged surface to the GPU: one staging buffer, one command buffer and
    // one submit for the whole batch -- and no wait. The submission is reaped by a later
    // frame (`reap_uploads`), so a streaming frame that has just received chunks does not
    // block on the transfer it queued. `flush()` calls this before it records any draw,
    // so a caller that never calls it still gets correct frames; a caller that uploads in
    // bulk (the V1 driver's region pass) should call it itself at the end of that loop, or
    // the transfer's cost is counted in the first frame instead of in the upload stage it
    // belongs to.
    // Draws every visible drawable's opaque surfaces for the sun's shadow map, inside the
    // caller's render pass with its pipeline bound. `params` is the shadow pass's own
    // parameter block, so the camera's draws are untouched.
    void draw_shadow(VkCommandBuffer cmd, VkPipelineLayout layout, IndirectParams& params,
                     const float light_matrix[16]);

    bool flush_uploads();
    // Blocks until every submitted batch has landed. The frame path never calls it: it
    // exists for a caller whose own clock is meant to include the transfer (the region
    // build) and for teardown.
    void wait_uploads() { reap_uploads(true); }

private:
    // Facing-bucket order for `Surface::facing_tris` and the draw split's runs:
    // the six cardinal directions then "other" (degenerate or non-cardinal, always
    // drawn). The values live in vk_render_device_types.hpp, which `Surface` is
    // sized by; the upload side keeps its own copy of the count and static_asserts.
    static constexpr uint32_t kFacingBuckets = rd_detail::kFacingBuckets;
    static constexpr uint32_t kFacingOther = rd_detail::kFacingOther;
    // The bookkeeping types live in vk_render_device_types.hpp (the file-size
    // split); these aliases keep `VulkanRenderDevice::Surface` and the
    // unqualified names inside the device's member functions exactly what they
    // were before the move.
    using Surface = rd_detail::Surface;
    using PendingIndexedDraw = rd_detail::PendingIndexedDraw;
    using MeshSlot = rd_detail::MeshSlot;
    using DrawableSlot = rd_detail::DrawableSlot;
    using StagingBlock = rd_detail::StagingBlock;
    using Slab = rd_detail::Slab;
    using RetiredRange = rd_detail::RetiredRange;
    using PendingCopy = rd_detail::PendingCopy;
    using InFlight = rd_detail::InFlight;
    using UploadObjects = rd_detail::UploadObjects;
    using WalkScratch = rd_detail::WalkScratch;
    using CullHot = rd_detail::CullHot;

    MeshSlot* find_mesh(render::MeshHandle handle);
    const MeshSlot* find_mesh(render::MeshHandle handle) const;
    DrawableSlot* find_drawable(render::DrawableHandle handle);
    void release_surfaces(MeshSlot& slot);

    // The upload half (vk_render_device_upload.cpp and vk_render_device_stage.cpp):
    // the layout check, the packed bytes and the batched submit that moves them.
    bool allocate_range(VkDeviceSize size, uint32_t& slab, VkDeviceSize& offset);
    void free_range(uint32_t slab, VkDeviceSize offset, VkDeviceSize size);
    void release_retired_ranges();
    void destroy_slabs();

    // Room for `size` bytes in the staging arena, 4-byte aligned. False when no block could
    // be made or reused; `offset` is inside `buffer` and `data` is the mapped address.
    bool staging_write(VkDeviceSize size, VkDeviceSize& offset, VkBuffer& buffer, uint8_t*& data);
    // Gives blocks back for reuse, and drops the ones past the free list's ceiling.
    void release_blocks(std::vector<StagingBlock>&& blocks);
    // Unmaps and destroys every staging block this device still holds (teardown only).
    void destroy_blocks();

    // `bucket_bounds` receives the surface's per-facing-bucket AABBs (min xyz,
    // max xyz per bucket, mesh space) when the facing histogram ran; untouched
    // otherwise. add_surface unions them into the mesh's own table.
    Surface stage_surface(const render::SurfaceView& view, float bucket_bounds[7][6]);
    void destroy_surface(Surface& surface);
    // Polls submitted batches and frees the finished ones. `all` blocks until every
    // batch has landed; the frame path never asks for that, only teardown and the one
    // hazard below do.
    void reap_uploads(bool all);
    // Upload slot lifecycle (vk_render_device_batch.cpp): hand out a reset pool, command buffer
    // and fence, take them back when the batch's fence has signalled, and destroy the lot at
    // device teardown.
    bool acquire_upload_objects(uint32_t queue_family, size_t& index);
    void destroy_upload_objects();
    // `host_visible` asks VMA for a host-writable type instead of a device-local
    // one; there is no third case in this tool and a flags argument would invite
    // callers to pick a memory type VMA is better at choosing.
    bool create_buffer(VkDeviceSize size, VkBufferUsageFlags usage, bool host_visible,
                       VkBuffer& buffer, VmaAllocation& allocation) const;
    uint32_t upload_queue_family() const;

    // The draw half (vk_render_device_draw.cpp). Non-const because it counts the
    // surfaces it recorded, which is what the driver prints.
    // The drawable's distance bucket for `dist_tris_`: 256-block steps, the last
    // bucket everything past 1280. No eye yet means the tail.
    [[nodiscard]] uint32_t distance_bucket(const DrawableSlot& drawable) const;
    // One drawable's surface loop for one pass, split out of the walk so the
    // parallel version (vk_render_device_walk.cpp) can run it on slices. The
    // per-drawable answers the frustum and facing tests produce -- `box_draws`,
    // `facing_mask`, `dist_bucket` -- are computed once by the caller and passed
    // in, and every counter lands in `scratch` for the merge. Returns whether
    // the mesh wears the water material, so the opaque walk can collect the
    // water pass's list in the same visit.
    bool plan_drawable(const DrawableSlot& drawable, const MeshSlot& mesh, bool water_pass,
                       uint32_t facing_mask, uint32_t dist_bucket, bool box_draws,
                       WalkScratch& scratch);
    // The parallel half of the same work: `walk_drawable_range` is one slice's
    // share of the table (vk_render_device_walk.cpp), `merge_walk_scratch`
    // folds a finished slice's counters and pending draws back into the
    // device's totals in slice order.
    void walk_drawable_range(uint32_t begin, uint32_t end, WalkScratch& scratch, bool hiz_on);
    void merge_walk_scratch(WalkScratch& scratch);
    // The indirect half of the same file: a visible chunk-or-water surface becomes
    // one DrawParams entry and one command per emitted facing run in its pass's
    // region (`pass` is 0 opaque, 1 water). Regions are append-only for the
    // frame, so a surface past a region's ceiling is dropped, never drawn wrong;
    // `indirect_emit` closes each pass with the draws still buffered.
    // `facing_mask` selects which of the surface's bucketed runs are
    // emitted; kFacingAllMask draws them all. `dist_bucket` is the drawable's
    // distance_bucket(), computed once per drawable by the walk. Everything
    // the append decides lands in `scratch` or at atomically reserved slots in
    // the mapped regions, so walk slices can run it concurrently.
    // The camera-vs-AABB backface mask for one surface: bit b set means bucket b
    // can produce a visible triangle. `seam_box` picks the drawable's bounds over
    // the mesh's, the same choice the frustum test makes.
    [[nodiscard]] uint32_t facing_mask(const DrawableSlot& drawable, const MeshSlot& mesh,
                                       bool seam_box) const;
    bool indirect_append(uint32_t pass, const DrawableSlot& drawable, const Surface& surface,
                         uint32_t facing_mask, uint32_t dist_bucket, WalkScratch& scratch);
    void indirect_emit(VkCommandBuffer cmd, uint32_t pass);
    // The indexed half of `indirect_emit`: sorts the pass's pending draws by
    // (slab, index type) and issues one bind+draw per group. See the .cpp.
    void indirect_emit_indexed(VkCommandBuffer cmd, uint32_t pass,
                               std::vector<PendingIndexedDraw>& pending);
    // Pushes the current slab buffer list into the params object's binding 1
    // when `slab_serial_` moved since the last call. Runs at the top of flush,
    // after the upload drain, so a slab created this frame is visible to draws
    // recorded after it.
    void sync_indirect_slabs();

    // Everything else the device accumulates into -- the frame's targets and
    // planes, the handle tables, the upload batch, the indirect cursors, the
    // probe histograms and the walk pool -- is a protected member of
    // VulkanRenderDeviceState (vk_render_device_state.hpp). Only the three
    // pointers the constructor initialises stay here, because the
    // mem-initialiser lives in vk_render_device.cpp.
    Context* context_ = nullptr;
    // Non-const: a pipeline that follows the scene pass rebuilds itself, and the device is
    // what owns the call for the three it draws with.
    ChunkPipeline* pipeline_ = nullptr;
    // Mutable: the liquid strip rewrites one layer of it a frame through
    // `TextureArray::write_layer` (`vk_liquid_frames.cpp`).
    TextureArray* textures_ = nullptr;
};

} // namespace vk1

#endif // FARLANDS_VK_RENDER_DEVICE_HPP
