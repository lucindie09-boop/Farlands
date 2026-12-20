#ifndef FARLANDS_CHUNK_RENDER_DATA_HPP
#define FARLANDS_CHUNK_RENDER_DATA_HPP
#include "core/base_types.hpp"
#include "core/chunk_data.hpp"
#include "mesh/mesh_streams.hpp"
#include "mesh/mesh_types.hpp"
#include "render/render_device.hpp"
// No godot include: this header held one for a `Vector2` that is now
// `farlands::Vec2 cull_growth`, and nothing here names a godot type any more. It
// was the single line keeping anything outside the engine from constructing the
// render data a chunk is stored with -- so `ChunkMap`, which is engine-free, could
// not be included from a Godot-free build.
#include <memory>
#include <atomic>
#include <limits>
#include <vector>

namespace VoxelEngine {

// -------------------------------------------------------------------------
// Per-chunk render data (stored in the chunk map)
// -------------------------------------------------------------------------
struct CachedFarChunkMesh {
    ChunkSurfaceStreams mesh_data;
    ChunkSurfaceStreams water_mesh_data;
    // The chunk upload's content hash (covers both surfaces). The far-region
    // upload combines these so a region rebuild with identical child geometry
    // does not repeat the whole region GPU upload.
    uint64_t content_hash = 0;
};

struct ChunkRenderData {
    std::unique_ptr<ChunkData> data;
    // What the GPU holds for this chunk, as the render seam's handles rather
    // than the engine's RIDs: index + generation, freed explicitly on the frame
    // thread. A default-constructed handle is invalid, so "nothing on the GPU"
    // is still one check with no second flag.
    render::MeshHandle mesh_;
    render::DrawableHandle instance_;
    bool is_mesh_dirty = true;
    std::atomic<int> pending_mesh_builds{0};
    std::atomic<int> pending_mesh_uploads{0};
    std::atomic<uint64_t> mesh_job_serial{0};
    
    // Version stamps for skipping redundant mesh builds
    uint32_t mesh_version = 1;
    uint32_t last_built_version = 0;
    uint32_t last_built_neighbor_versions[6] = {0, 0, 0, 0, 0, 0};

    // Bitmask of dirty 16³ sub-chunks (bit 0..7, (x*2 + y*2*2 + z*2*2*2) encoding).
    // 0xFF = all dirty (initial state), 0 = nothing dirty.
    uint8_t dirty_subchunks = 0xFF;

    // Block-level dirty bbox accumulated from set_block edits. Drives partial
    // remeshing so a single-block edit rebuilds only a ~3³ neighborhood instead
    // of the whole 16³ sub-chunk. [min, max] inclusive; empty when min > max.
    int32_t dirty_min_x = std::numeric_limits<int32_t>::max();
    int32_t dirty_min_y = std::numeric_limits<int32_t>::max();
    int32_t dirty_min_z = std::numeric_limits<int32_t>::max();
    int32_t dirty_max_x = std::numeric_limits<int32_t>::min();
    int32_t dirty_max_y = std::numeric_limits<int32_t>::min();
    int32_t dirty_max_z = std::numeric_limits<int32_t>::min();

    bool has_dirty_bbox() const {
        return dirty_min_x <= dirty_max_x && dirty_min_y <= dirty_max_y && dirty_min_z <= dirty_max_z;
    }

    void mark_block_dirty(int32_t lx, int32_t ly, int32_t lz) {
        if (lx < dirty_min_x) dirty_min_x = lx;
        if (ly < dirty_min_y) dirty_min_y = ly;
        if (lz < dirty_min_z) dirty_min_z = lz;
        if (lx > dirty_max_x) dirty_max_x = lx;
        if (ly > dirty_max_y) dirty_max_y = ly;
        if (lz > dirty_max_z) dirty_max_z = lz;
    }

    void reset_dirty_bbox() {
        dirty_min_x = std::numeric_limits<int32_t>::max();
        dirty_min_y = std::numeric_limits<int32_t>::max();
        dirty_min_z = std::numeric_limits<int32_t>::max();
        dirty_max_x = std::numeric_limits<int32_t>::min();
        dirty_max_y = std::numeric_limits<int32_t>::min();
        dirty_max_z = std::numeric_limits<int32_t>::min();
    }

    // Content hash for upload deduplication (0 = unset/first upload). Covers
    // both the opaque and the water mesh (see MeshBuildTask::execute).
    uint64_t mesh_content_hash = 0;

    // What the GPU actually holds for this chunk, per surface. Written on every
    // real upload and left alone on a deduplicated one (the mesh RID did not
    // change either), so this is a mirror of the GPU, not of the last build.
    // The water count is what catches "this chunk has liquid in its data and no
    // liquid geometry on screen".
    uint32_t uploaded_solid_vertices = 0;
    uint32_t uploaded_water_vertices = 0;

    // Last mesh_version the liquid-geometry invariant was checked at, so a
    // genuinely water-free build cannot trigger an endless rebuild loop.
    uint32_t liquid_check_version = 0;

    // Whether the shader material has been set on this mesh RID (avoids redundant RS calls)
    bool material_set = false;

    // How far the world effects' culling compensation has grown this chunk's
    // instance AABB: the growth sideways and the growth downward (both 0 = the
    // mesh's own box, which is also what a world with both effects switched off
    // wants). Kept so the per-block refresh can skip the RenderingServer call
    // for every chunk whose margin did not really change - which is all of them
    // while the camera is standing still. See core/world_cull.hpp's
    // `world_cull_growth`; a negative component means never touched.
    farlands::Vec2 cull_growth{-1.0f, -1.0f};

    // Track the last built detail level for LOD transitions
    float last_built_detail_level = 1.0f;

    // The detail level actually uploaded to the GPU. last_built_detail_level is
    // assigned when a build is enqueued, so it can lead the mesh by a frame or
    // more; this one follows the mesh RID's surfaces exactly.
    float uploaded_detail_level = 0.0f;

    // Our mirror of the instance's RenderingServer visibility. The logical
    // helpers (is_chunk_within_render_distance, is_far_region_active_for_chunk)
    // are not enough to tell what the frame actually draws.
    bool instance_visible = false;

    // Quad cache + light checksums from the last build, used for partial
    // remeshing of block edits (carried forward for everything outside the
    // dirty region). Only populated for chunks near the player.
    std::vector<CachedQuad> cached_quads;
    MeshLightChecksums light_checksums;

    // Whether the last applied build used the per-face (non-greedy) fallback.
    bool last_built_greedy_mode = true;

    // Cached packed mesh for merged far-field region rendering.
    std::shared_ptr<CachedFarChunkMesh> far_mesh_cache;

        // Only reader: swapping what is stored is a change to these lines.
        [[nodiscard]] render::MeshHandle mesh() const { return mesh_; }
        void set_mesh(render::MeshHandle mesh) { mesh_ = mesh; }

        // Only reader: swapping what is stored is a change to these lines.
        [[nodiscard]] render::DrawableHandle instance() const { return instance_; }
        void set_instance(render::DrawableHandle instance) { instance_ = instance; }
};

// -------------------------------------------------------------------------
// Completed mesh from worker thread
// -------------------------------------------------------------------------
struct CompletedMesh {
    int32_t chunk_x = 0;
    int32_t chunk_y = 0;
    int32_t chunk_z = 0;
    uint64_t epoch = 0;
    uint64_t mesh_job_serial = 0;
    ChunkRenderData* source_chunk = nullptr;
    ChunkSurfaceStreams mesh_data;
    ChunkSurfaceStreams water_mesh_data;
    uint64_t mesh_content_hash = 0;
    float detail_level = 1.0f;
    // Quad cache + light checksums for partial remeshing of the next edit.
    std::vector<CachedQuad> quads;
    MeshLightChecksums light_checksums;
    // Emitter mode used by this build (greedy vs per-face fallback).
    bool greedy_mode = true;
    // Snapshot of dirty_subchunks taken at enqueue (apply clears only these bits).
    uint8_t dirty_subchunks = 0xFF;
};

} // namespace VoxelEngine

#endif // FARLANDS_CHUNK_RENDER_DATA_HPP
