#ifndef FARLANDS_VK_RENDER_DEVICE_TYPES_HPP
#define FARLANDS_VK_RENDER_DEVICE_TYPES_HPP

// The VulkanRenderDevice's private bookkeeping types, moved out of
// vk_render_device.hpp verbatim so the class header stays under the file-size
// cap. The class aliases each one (`using Surface = rd_detail::Surface;` etc.),
// so `VulkanRenderDevice::Surface` and every unqualified use inside the device's
// member functions name exactly what they named before — these are the same
// types, in a namespace only this header's includers see.
//
// `kFacingBuckets` / `kFacingOther` live here because `Surface::facing_tris`
// is sized by them; the class keeps same-named constants forwarding to these,
// and the upload side's copy in vk_render_device_stage.cpp static_asserts
// against the class's.

#include "render/render_device.hpp"
#include "src/client/render/vk_context.hpp"

#include <cstdint>
#include <map>
#include <vector>

namespace vk1 {
namespace rd_detail {

// Facing-bucket order for `Surface::facing_tris` and the draw split's runs:
// the six cardinal directions then "other" (degenerate or non-cardinal, always
// drawn). The upload side keeps its own copy of the count and static_asserts.
inline constexpr uint32_t kFacingBuckets = 7;
inline constexpr uint32_t kFacingOther = 6;
// The drawn-triangle distance histogram's bucket count: 256-block steps with
// the last bucket the tail past 1280. WalkScratch is sized by it.
inline constexpr uint32_t kDistBuckets = 6;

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
    uint64_t stream_offsets[VoxelEngine::render::kChunkStreamCount] = {0, 0, 0, 0};
    uint64_t index_offset = 0;
    // Which pipeline records this surface. The default is the chunk one; the far
    // field's surfaces wear `lod_material_` instead. It has to live per surface
    // because a mesh's material is set per surface in the seam, and V1 records a
    // draw per surface.
    VoxelEngine::render::MaterialId material = VoxelEngine::render::kInvalidMaterial;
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
    // The occlusion probe's per-draw tags, packed facing | dist << 8: which
    // facing run this command is and the drawable's distance band. Only the
    // probe reads it; the draw itself ignores it.
    uint32_t probe_meta = 0;
};

struct MeshSlot {
    bool live = false;
    uint32_t generation = 1;
    std::vector<Surface> surfaces;
    // The box the mesh is drawn at, in the mesh's own space -- the seam's
    // `set_mesh_bounds`, which the mesh manager fills with the chunk's box. The
    // drawable's transform places it; `has_bounds` is false for a mesh nobody
    // described, and such a mesh is always drawn.
    VoxelEngine::render::Bounds bounds{};
    bool has_bounds = false;
    // Per-facing-bucket bounds in the same mesh space, accumulated at upload
    // from each surface's facing histogram: the Hi-Z test's per-run boxes.
    // `bucket_mask` names the buckets any surface produced; `has_unbucketed`
    // says a surface never got bucketed (non-indexed, or face-cull off), which
    // is the case the whole-mesh verdict covers.
    float bucket_bounds[kFacingBuckets][6] = {};
    uint32_t bucket_mask = 0;
    bool has_unbucketed = false;
    // Surfaces per pass (0 opaque, 1 water), kept current at every surface
    // mutation so the culled-drawable counter path never walks `surfaces`.
    uint32_t pass_surfaces[2] = {};
};

struct DrawableSlot {
    bool live = false;
    uint32_t generation = 1;
    bool visible = true;
    VoxelEngine::render::MeshHandle mesh{};
    // The transform's translation column and whether the set matrix was a pure
    // translation -- everything the walk, the facing mask, the distance bucket
    // and the Hi-Z bucket bounds ever read. The full matrix was write-only:
    // every caller sets a translation, and a rotated one only ever fed the
    // translation check, which is now `is_translation`, computed once here.
    float origin[3] = {0.0f, 0.0f, 0.0f};
    bool is_translation = true;
    // The seam's per-drawable cull box: the mesh's own box grown for the world bend, in
    // the mesh's space, which the origin above then places (the bend's own box is
    // local too -- `tests/test_world_bend.cpp` says so). Kept only when the seam
    // supplied one; otherwise the test uses the mesh's box, which is the same thing.
    VoxelEngine::render::Bounds bounds{};
    bool has_bounds = false;
    // Member of the walk's compact `cull_order_` list: live, visible and bound
    // to a valid mesh. Cleared lazily on the same transitions; the walk skips
    // cleared entries until flush compacts the list.
    bool hot = false;
    // Has an entry in `cull_order_`, hot or tombstoned. A slot shown again before
    // compaction reuses that entry; appending another would draw it twice.
    bool listed = false;
};

// The walk's per-hot-drawable record, parallel to `cull_order_`: the world AABB
// plus the two facts a frustum-culled drawable still needs (its opaque surface
// count for the tested/culled counters, whether it has water surfaces for the
// water pass's list). A culled drawable answers entirely from this 32-byte
// record and never touches its DrawableSlot or MeshSlot; survivors resolve
// both as before. Rebuilt wholesale when `cull_hot_dirty_` -- any mutation of
// a bound mesh's surfaces, bounds or pass split, or of a drawable's box or
// origin -- so during streaming it refreshes most frames and settled it never
// does.
struct CullHot {
    static constexpr uint32_t kBox = 1u;    // a cull box exists (drawable's or mesh's)
    static constexpr uint32_t kWater = 2u;  // the mesh has water-pass surfaces
    static constexpr uint32_t kSkip = 4u;   // mesh gone or surfaceless: the walk skips it
    float center[3] = {};
    float half[3] = {};
    uint32_t pass0 = 0;  // opaque surface count, for the culled counters
    uint32_t flags = kSkip;
};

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

// One copy still to be recorded: the destination buffer exists already (an
// allocation only), the bytes sit in the staging block at `offset`.
struct PendingCopy {
    VkBuffer destination = VK_NULL_HANDLE;
    VkBuffer source = VK_NULL_HANDLE;
    VkDeviceSize dst_offset = 0;
    VkDeviceSize offset = 0;
    VkDeviceSize size = 0;
};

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

// One slice's private emit state for the parallel cull walk
// (vk_render_device_walk.cpp): every counter the serial walk used to bump on
// the device, plus the slice's pending indexed draws for both passes. The
// params entries and plain commands are NOT staged -- they are written
// straight into the mapped regions at atomically reserved slots -- so a merge
// is counters plus the pending vectors, in slice order.
struct WalkScratch {
    // Indexed draws awaiting indirect_emit's (slab, index type) sort, per pass.
    std::vector<PendingIndexedDraw> indexed[2];
    // A water-pass drawable collected during the opaque walk, with the per-
    // drawable values the water plan would otherwise recompute.
    struct WaterItem {
        const DrawableSlot* drawable = nullptr;
        const MeshSlot* mesh = nullptr;
        uint32_t facing_mask = 0;
        uint32_t dist_bucket = 0;
        bool box_draws = true;
    };
    std::vector<WaterItem> water;
    uint64_t tested = 0;
    uint64_t culled = 0;
    uint64_t unbounded = 0;
    uint64_t drawn_surfaces = 0;
    uint64_t drawn_vertices = 0;
    uint64_t drawn_triangles = 0;
    uint64_t hiz_culled_runs = 0;
    uint64_t integrity_frame[2] = {};
    uint64_t integrity_events = 0;
    uint64_t dist_tris[kDistBuckets] = {};
    uint64_t facing_frame[kFacingBuckets + 2] = {};
    // --walk-profile's per-phase tsc ticks; zero unless the flag is on.
    uint64_t prof[6] = {};
};

} // namespace rd_detail
} // namespace vk1

#endif // FARLANDS_VK_RENDER_DEVICE_TYPES_HPP
