#ifndef FARLANDS_VK_RENDER_DEVICE_HPP
#define FARLANDS_VK_RENDER_DEVICE_HPP

// -----------------------------------------------------------------------------
// A `render::RenderDevice` over the Vulkan context. Agent B's file.
//
// This is the whole point of V1: the chunk path already draws through this
// interface (src/render/render_device.hpp), so a second implementation is
// evidence about the seam rather than a bespoke demo. The handles are the
// interface's handles; the streams are the interface's four streams; nothing
// here knows what a chunk is.
//
// The two extra entry points are what a Vulkan backend needs that the Godot one
// gets for free: which command buffer to record into, and the camera.
// -----------------------------------------------------------------------------

#include "render/render_device.hpp"
#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_frustum.hpp"
#include "tools/vk/vk_indirect.hpp"
#include "tools/vk/vk_lod_pipeline.hpp"

#include <cstdint>
#include <map>
#include <vector>

namespace vk1 {

class WaterPipeline;
class IndirectParams;
class EnvironmentBuffer;

// The engine's render seam lives in VoxelEngine::render; the alias keeps the
// `render::` spellings in this file the same ones the engine's own code uses.
namespace render = VoxelEngine::render;

class ChunkPipeline;
class TextureArray;

class VulkanRenderDevice final : public render::RenderDevice {
public:
    // `lod_pipeline` is the far field's second pipeline, or null for a run that does
    // not draw one. It is installed through `set_lod_pipeline` in practice -- the
    // streaming world builds it after this device exists -- so both are supported.
    VulkanRenderDevice(Context& context, ChunkPipeline& pipeline,
                       TextureArray& textures, LodPipeline* lod_pipeline = nullptr);
    ~VulkanRenderDevice() override;

    // Installs (or clears) the far field's pipeline and registers its material, whose
    // id `lod_material` reports. Registering twice is a lookup, so a second call with
    // the same pipeline is free; clearing it invalidates the id.
    void set_lod_pipeline(LodPipeline* lod_pipeline);
    [[nodiscard]] render::MaterialId lod_material() const { return lod_material_; }
    // Installs (or clears) the water pipeline and registers its material, the same way
    // the far field's is installed: a surface wearing the returned id is recorded with
    // that pipeline instead of the chunk one. Calling it twice is a lookup.
    void set_water_pipeline(WaterPipeline* water_pipeline);
    // Keeps every pipeline this device draws with valid after the scene pass is rebuilt (an
    // MSAA change; a resize does not rebuild it). The chunk, water and far-field pipelines all
    // name that pass, so they all follow it; the frame's pass list calls this once a frame,
    // before anything is drawn.
    void sync_scene_pass(VkRenderPass pass, uint64_t generation);
    [[nodiscard]] render::MaterialId water_material() const { return water_material_; }
    // The values the far field's shader takes beyond the vertex data (clip disc, water
    // layer, fog band). The presenter writes them; the draw pushes them, because a
    // draw is the only place that knows which pipeline it is recording.
    void set_lod_params(const LodDrawParams& params) { lod_params_ = params; }
    // What the streaming world needs to build the far field's pipeline: the device's
    // context and the texture array's layout, which is set 0 of both pipelines.
    [[nodiscard]] Context& context() const { return *context_; }
    [[nodiscard]] VkDescriptorSetLayout texture_layout() const;

    // Where to record this frame, from Context::begin_frame. The render pass is
    // already open: this device records draws into `cmd` and nothing else.
    void begin_frame(const FrameTarget& target);
    // Column-major model-view-projection for the drawables of this frame. The
    // scene driver sets it once per frame; the godot backend would take it from
    // the camera node instead.
    void set_view_projection(const float view_projection[16]);
    // The eye, for the one order a device can get right on its own: the water's material
    // blends (`blend_mix`, `depth_draw_always` in the game's own water shader), so water is
    // drawn after every opaque surface and back to front. The game gets that from the
    // engine's transparent pass; V1 sorts here.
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
    // surfaces with no bounds set, and the far field's, are not counted at all, so the
    // ratio describes the chunks and not the four tiles drawn around them.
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
        return {dist_tris_, occ_frame_, facing_frame_};
    }

    // Move every staged surface to the GPU: one staging buffer, one command buffer and
    // one submit for the whole batch -- and no wait. The submission is reaped by a later
    // frame (`reap_uploads`), so a streaming frame that has just received chunks does not
    // block on the transfer it queued. `flush()` calls this before it records any draw,
    // so a caller that never calls it still gets correct frames; a caller that uploads in
    // bulk (the V1 driver's region pass) should call it itself at the end of that loop, or
    // the transfer's cost is counted in the first frame instead of in the upload stage it
    // belongs to.
    bool flush_uploads();
    // Blocks until every submitted batch has landed. The frame path never calls it: it
    // exists for a caller whose own clock is meant to include the transfer (the region
    // build) and for teardown.
    void wait_uploads() { reap_uploads(true); }

private:
    // Facing-bucket order for `Surface::facing_tris` and the draw split's runs:
    // the six cardinal directions then "other" (degenerate or non-cardinal, always
    // drawn). The upload side keeps its own copy of the count and static_asserts.
    static constexpr uint32_t kFacingBuckets = 7;
    static constexpr uint32_t kFacingOther = 6;
    // One surface's GPU bytes as a range in one of the device's slabs
    // (`vk_render_device_slabs.cpp`): one buffer per surface was thousands of
    // VkBuffer objects and VMA suballocations for bytes the draw path only reads at
    // an offset. A surface's streams are packed in order inside its range, and the
    // offsets below are absolute in the slab so the draw path is unchanged.
    struct Surface {
        VkBuffer buffer = VK_NULL_HANDLE;
        uint32_t slab = UINT32_MAX;
        uint64_t range_offset = 0;
        uint64_t range_size = 0;
        uint32_t vertex_count = 0;
        uint32_t index_count = 0;
        bool indexed = false;
        VkIndexType index_type = VK_INDEX_TYPE_UINT32;
        uint64_t stream_offsets[render::kChunkStreamCount] = {0, 0, 0, 0};
        uint64_t index_offset = 0;
        // Which pipeline records this surface. The default is the chunk one; the far
        // field's surfaces wear `lod_material_` instead. It has to live per surface
        // because a mesh's material is set per surface in the seam, and V1 records a
        // draw per surface.
        render::MaterialId material = render::kInvalidMaterial;
        // Triangles per cardinal-facing bucket (+x,-x,+y,-y,+z,-z,other), counted at
        // upload and reordered into so each bucket is one contiguous index range.
        // All zero means the surface was not bucketed (non-indexed, e.g. far field).
        uint32_t facing_tris[kFacingBuckets] = {};
    };

    // An indexed surface's draw, held CPU-side until `indirect_emit` sorts the
    // pass's list by (slab, index type) and writes the VkDrawIndexedIndirectCommand
    // run: one vkCmdBindIndexBuffer + vkCmdDrawIndexedIndirect per group, because
    // an indirect call binds exactly one index buffer. `first_instance` is the
    // params slot, so reordering the commands never moves a surface's parameters.
    struct PendingIndexedDraw {
        uint32_t slab = 0;
        VkIndexType index_type = VK_INDEX_TYPE_UINT32;
        uint32_t first_index = 0;  // index_offset in index units
        uint32_t index_count = 0;
        uint32_t first_instance = 0;
    };

    struct MeshSlot {
        bool live = false;
        uint32_t generation = 1;
        std::vector<Surface> surfaces;
        // The box the mesh is drawn at, in the mesh's own space -- the seam's
        // `set_mesh_bounds`, which the mesh manager fills with the chunk's box. The
        // drawable's transform places it; `has_bounds` is false for a mesh nobody
        // described, and such a mesh is always drawn.
        render::Bounds bounds{};
        bool has_bounds = false;
    };

    struct DrawableSlot {
        bool live = false;
        uint32_t generation = 1;
        bool visible = true;
        render::MeshHandle mesh{};
        // Column-major, exactly what the vertex shader's mat4 wants.
        float transform[16] = {1.0f, 0.0f, 0.0f, 0.0f,
                               0.0f, 1.0f, 0.0f, 0.0f,
                               0.0f, 0.0f, 1.0f, 0.0f,
                               0.0f, 0.0f, 0.0f, 1.0f};
        // The seam's per-drawable cull box: the mesh's own box grown for the world bend, in
        // the mesh's space, which the transform above then places (the bend's own box is
        // local too -- `tests/test_world_bend.cpp` says so). Kept only when the seam
        // supplied one; otherwise the test uses the mesh's box, which is the same thing.
        render::Bounds bounds{};
        bool has_bounds = false;
    };

    MeshSlot* find_mesh(render::MeshHandle handle);
    const MeshSlot* find_mesh(render::MeshHandle handle) const;
    DrawableSlot* find_drawable(render::DrawableHandle handle);
    void release_surfaces(MeshSlot& slot);

    // The upload half (vk_render_device_upload.cpp): the layout check, the packed
    // bytes and the batched submit that moves them.
    // One copy still to be recorded: the destination buffer exists already (an
    // allocation only), the bytes sit in `pending_bytes_` at `offset`.
    // A host-visible block of staging bytes, mapped once and written directly by
    // `stage_surface`: the surface's packed bytes land here, and the copy the GPU runs reads
    // from here. That is one write and no second copy, and nothing is allocated at flush. A
    // block travels with the batch that reads it and comes back to `free_blocks_` when the
    // fence signals.
    struct StagingBlock {
        VkBuffer buffer = VK_NULL_HANDLE;
        VmaAllocation allocation = VK_NULL_HANDLE;
        void* mapped = nullptr;
        VkDeviceSize capacity = 0;
        VkDeviceSize used = 0;
    };

    // The device-local arena (vk_render_device_slabs.cpp): a few large buffers,
    // each surface a range inside one. Free ranges are a sorted map per slab,
    // coalesced on release so a large surface can reuse adjacent holes.
    struct Slab {
        VkBuffer buffer = VK_NULL_HANDLE;
        VmaAllocation allocation = VK_NULL_HANDLE;
        VkDeviceSize capacity = 0;
        std::map<VkDeviceSize, VkDeviceSize> free;
    };
    struct RetiredRange {
        uint32_t slab = UINT32_MAX;
        VkDeviceSize offset = 0;
        VkDeviceSize size = 0;
    };
    bool allocate_range(VkDeviceSize size, uint32_t& slab, VkDeviceSize& offset);
    void free_range(uint32_t slab, VkDeviceSize offset, VkDeviceSize size);
    void release_retired_ranges();
    void destroy_slabs();

    struct PendingCopy {
        VkBuffer destination = VK_NULL_HANDLE;
        VkBuffer source = VK_NULL_HANDLE;
        VkDeviceSize dst_offset = 0;
        VkDeviceSize offset = 0;
        VkDeviceSize size = 0;
    };

    // Room for `size` bytes in the staging arena, 4-byte aligned. False when no block could
    // be made or reused; `offset` is inside `buffer` and `data` is the mapped address.
    bool staging_write(VkDeviceSize size, VkDeviceSize& offset, VkBuffer& buffer, uint8_t*& data);
    // Gives blocks back for reuse, and drops the ones past the free list's ceiling.
    void release_blocks(std::vector<StagingBlock>&& blocks);
    // Unmaps and destroys every staging block this device still holds (teardown only).
    void destroy_blocks();

    Surface stage_surface(const render::SurfaceView& view);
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
    // surfaces it recorded, which is what the driver prints. Returns whether the mesh
    // wears the water material, so `flush` collects the water pass in the same loop.
    // The drawable's distance bucket for `dist_tris_`: 256-block steps, the last
    // bucket everything past 1280. No eye yet means the tail.
    [[nodiscard]] uint32_t distance_bucket(const DrawableSlot& drawable) const;
    bool record_drawable(VkCommandBuffer cmd, const DrawableSlot& drawable, const MeshSlot& mesh,
                         bool water_pass);
    // The indirect half of the same file: a visible chunk-or-water surface becomes
    // one DrawParams entry and one command per emitted facing run in its pass's
    // region (`pass` is 0 opaque, 1 water). A full region is emitted on the spot
    // and refilled, so no surface is ever dropped for lack of room;
    // `indirect_emit` closes each pass with the draws still buffered. The far
    // field never comes here: it keeps its own pipeline, push block and vertex
    // buffers. `facing_mask` selects which of the surface's bucketed runs are
    // emitted; kFacingAllMask draws them all.
    // The camera-vs-AABB backface mask for one surface: bit b set means bucket b
    // can produce a visible triangle. `seam_box` picks the drawable's bounds over
    // the mesh's, the same choice the frustum test makes.
    [[nodiscard]] uint32_t facing_mask(const DrawableSlot& drawable, const MeshSlot& mesh,
                                       bool seam_box) const;
    bool indirect_append(VkCommandBuffer cmd, uint32_t pass, const DrawableSlot& drawable,
                         const Surface& surface, uint32_t facing_mask);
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

    // The layout of the pipeline bound by the last recorded surface of this flush, so
    // the bind and the descriptor-set bind happen when the pipeline CHANGES rather than
    // per surface. A frame is ~5,000 chunk surfaces wearing one material: binding the
    // same pipeline 5,000 times measured 2.41 -> 4.00 ms a frame (standing, back to
    // back at bfa9c6d and after), which is what this field exists to undo.
    VkPipelineLayout bound_layout_ = VK_NULL_HANDLE;
    Context* context_ = nullptr;
    // Non-const: a pipeline that follows the scene pass rebuilds itself, and the device is
    // what owns the call for the three it draws with.
    ChunkPipeline* pipeline_ = nullptr;
    // Mutable: the liquid strip rewrites one layer of it a frame through
    // `TextureArray::write_layer` (`vk_liquid_frames.cpp`).
    TextureArray* textures_ = nullptr;
    // The frame environment's buffer (set 1 of the chunk and water layouts), kept as
    // the object rather than a set so the bind can pick this frame's slot.
    const EnvironmentBuffer* environment_buffer_ = nullptr;
    // The indirect draw's params+commands object (set 2 of the chunk and water
    // layouts). Null only before the scene driver installs it.
    IndirectParams* indirect_ = nullptr;
    // Draws accumulated per pass this frame. Two cursors, not one: the params
    // cursor is monotonic for the whole frame because a surface's facing runs
    // share its params entry through firstInstance and emit never frees params;
    // the command cursor counts only this emit batch's plain commands and resets
    // in `indirect_emit`, as does the pending indexed list. A region that fills
    // mid-pass is emitted on the spot, so no surface is ever dropped for lack of
    // room; `indirect_emit` closes each pass with what is still buffered. The far
    // field never comes here: it keeps its own pipeline, push block and vertex
    // buffers.
    uint32_t indirect_params_next_[IndirectParams::kPassCount] = {0, 0};
    uint32_t indirect_cmd_next_[IndirectParams::kPassCount] = {0, 0};
    static constexpr uint32_t kFacingAllMask = (1u << kFacingBuckets) - 1u;
    bool facing_cull_enabled_ = false;
    std::vector<PendingIndexedDraw> indirect_indexed_[IndirectParams::kPassCount];
    // False keeps every surface on the pull-index path (the shader fetches the
    // index itself); true routes indexed surfaces through real
    // vkCmdDrawIndexedIndirect calls so the vertex cache can reuse shading.
    bool indexed_draws_ = true;
    LodPipeline* lod_pipeline_ = nullptr;
    render::MaterialId lod_material_ = render::kInvalidMaterial;
    LodDrawParams lod_params_{};
    WaterPipeline* water_pipeline_ = nullptr;
    render::MaterialId water_material_ = render::kInvalidMaterial;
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

    std::vector<MeshSlot> meshes_;
    std::vector<DrawableSlot> drawables_;
    std::vector<const void*> materials_;
    // The upload batch: every staged surface's bytes in one host buffer, and the
    // copies that will move them. Appended per surface, drained by `flush_uploads`.
    // The staging arena: the block being filled is last, and the blocks that have landed and
    // can be filled again wait in `free_blocks_`.
    std::vector<StagingBlock> staging_blocks_;
    std::vector<StagingBlock> free_blocks_;
    std::vector<PendingCopy> pending_copies_;
    // A batch already submitted. Its staging blocks and destination list have to outlive the
    // submission: they are freed once the fence signals. The command pool, command buffer and
    // fence themselves are a reusable slot from `upload_objects_`, not owned by the batch.
    struct InFlight {
        size_t objects = 0;  // index into `upload_objects_`
        // The staging bytes this batch reads: they may not be reused until the fence signals.
        std::vector<StagingBlock> blocks;
        // The copies this batch submitted, with the slab ranges they write: a range
        // destroyed meanwhile has to wait for the copy (or land the batch) rather than
        // be handed to another surface while the GPU is still writing it.
        std::vector<PendingCopy> copies;
    };
    // One reusable upload slot: one command pool, the primary command buffer allocated from it,
    // and the fence that signals when the submission has finished. Keeping them for the life
    // of the device means a batch reuses a reset pool and fence instead of creating and
    // destroying three Vulkan objects every flush.
    struct UploadObjects {
        VkFence fence = VK_NULL_HANDLE;
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        bool in_use = false;
    };
    // A surface range whose owner was destroyed while the previous frame's command
    // buffer could still name it. Returned to its slab in `begin_frame`, after
    // Context::begin_frame has waited the in-flight frame's fence; freeing it at
    // destroy time was the validation layer's "buffer still in use by
    // VkCommandBuffer" during streaming.
    std::vector<Slab> slabs_;
    // Bumped whenever a slab is created or the whole set is destroyed; flush
    // compares it against `indirect_slabs_synced_` to know the descriptor set's
    // slab array is stale and rewrites it (`sync_indirect_slabs`).
    uint32_t slab_serial_ = 0;
    uint32_t indirect_slabs_synced_ = UINT32_MAX;
    std::vector<RetiredRange> retired_ranges_;
    std::vector<InFlight> in_flight_;
    std::vector<UploadObjects> upload_objects_;
    uint32_t failed_uploads_ = 0;
    uint32_t skipped_surfaces_ = 0;
    uint32_t drawn_surfaces_ = 0;
    uint32_t drawn_vertices_ = 0;
    uint32_t drawn_triangles_ = 0;
    bool draw_tiny_ = false;
    // Occlusion probe state: `probe_tris_` is this frame's queried draws in emit
    // order, zipped next flush against the results the context read back;
    // `occ_frame_` is the most recently zipped frame's totals, five uint64s in
    // FrameGeometry's order (draws, occluded draws, tris, occluded tris, samples).
    bool occlusion_probe_ = false;
    std::vector<uint32_t> probe_tris_;
    uint64_t occ_frame_[5] = {};
    // Distance histogram of drawn triangles, six buckets of 256 blocks out to the
    // far render distance and one tail; the LOD question is how much of the frame's
    // geometry sits far enough out that a coarser tier could carry it.
    static constexpr uint32_t kDistBuckets = 6;
    uint64_t dist_tris_[kDistBuckets] = {};
    // The facing experiment's per-frame totals, handed to FrameGeometry as one
    // array: [0..6] drawn triangles per facing bucket, [7] the triangles the
    // camera mask would have removed (the estimate, drawn or not), [8] the
    // indirect commands the pass actually emitted (surfaces split into runs).
    uint64_t facing_frame_[kFacingBuckets + 2] = {};
};

} // namespace vk1

#endif // FARLANDS_VK_RENDER_DEVICE_HPP
