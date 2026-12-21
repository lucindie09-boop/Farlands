#ifndef FARLANDS_MESH_FAR_REGION_HPP
#define FARLANDS_MESH_FAR_REGION_HPP

// One far region's render state, at namespace scope so mesh_manager.hpp stays
// under the file-size cap. Only MeshManager's own translation units see it:
// the type moved verbatim out of the class when the visibility work pushed the
// header over.

#include "core/base_types.hpp"
#include "mesh/chunk_render_data.hpp"
#include "render/render_device.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace VoxelEngine {

struct FarRegionRenderData {
    // The far region is on the seam like a chunk is: the surface is built on
    // the frame thread now (see mesh_manager_region_upload.cpp), so the
    // device is the only thing that creates or fills either handle.
    render::MeshHandle mesh_;
    render::DrawableHandle instance_;
    // As on ChunkRenderData: how far the compensation has grown this
    // region's cull box, so an unchanged margin costs no RenderingServer
    // call. Negative = never touched.
    farlands::Vec2 cull_growth{-1.0f, -1.0f};
    bool dirty = false;
    bool active = false;
    // An active region with a far chunk missing from its current mesh has a
    // visible coverage gap, and one with a full-detail chunk still in its
    // mesh draws that chunk twice. Skip the coalescing delay for both.
    bool needs_immediate_rebuild = false;
    std::atomic<int> pending_builds{0};
    uint64_t revision = 0;
    std::vector<uint64_t> active_chunk_keys;
    // The incremental visibility pass walks this region's members a few at a
    // time; the full walk was measured at 4.2 ms on one crossing frame.
    size_t member_sync_cursor = 0;
    bool member_sync_pending = false;
    // Every far-cached child of this region, maintained by the dirty marks
    // themselves. The scheduler used to rescan all 64 chunk-map shards per
    // build, which cost ~3 ms on a crossing frame.
    std::unordered_map<uint64_t, std::shared_ptr<CachedFarChunkMesh>> far_sources;
    // Chunks that left the active mesh in the last upload. They must be
    // shown again on the incremental pass rather than by a full-member walk
    // inside the upload itself.
    std::vector<uint64_t> visibility_extra_keys;
    size_t visibility_extra_cursor = 0;
    // What the region's mesh RID currently holds. Reset by
    // free_far_region_resources, so a skipped upload can never leave the
    // region without geometry.
    uint64_t uploaded_content_hash = 0;
    // Uploads in flight for this region. A newer build must not clear or
    // reuse the RID that is on screen; the region keeps drawing the last
    // complete mesh until the replacement is finished and swapped in.
    int32_t pending_uploads = 0;
    std::chrono::steady_clock::time_point last_dirty_at{};
    int32_t region_size_xz = 4;
    // The eligibility inputs this region's members were last synced under: the
    // player chunk and the three distance settings. The full visibility walk
    // skips a region whose box cannot have flipped under any of them, which is
    // what keeps a crossing from re-walking every member in the world.
    bool visibility_synced = false;
    // `active` is an input to every member's show/hide decision (in_region_mesh),
    // so a region that flips active state owes its members a re-sync even when
    // no eligibility shell was straddled -- the sources<2 free path is exactly
    // that case, and skipping it leaves members hidden forever.
    bool sync_active = false;
    int32_t sync_player_x = 0;
    int32_t sync_player_y = 0;
    int32_t sync_player_z = 0;
    int32_t sync_render_distance = -1;
    int32_t sync_lod_distance = -1;
    int32_t sync_far_lod_distance = -1;

    // Only reader: swapping what is stored is a change to these lines.
    [[nodiscard]] render::MeshHandle mesh() const { return mesh_; }
    void set_mesh(render::MeshHandle mesh) { mesh_ = mesh; }

    // Only reader: swapping what is stored is a change to these lines.
    [[nodiscard]] render::DrawableHandle instance() const { return instance_; }
    void set_instance(render::DrawableHandle instance) { instance_ = instance; }
};

} // namespace VoxelEngine

#endif // FARLANDS_MESH_FAR_REGION_HPP
