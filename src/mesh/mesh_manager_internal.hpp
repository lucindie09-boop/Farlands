#ifndef FARLANDS_MESH_MANAGER_INTERNAL_HPP
#define FARLANDS_MESH_MANAGER_INTERNAL_HPP

// Internal header shared by the MeshManager translation units (mesh_manager.cpp,
// mesh_manager_worker.cpp, mesh_manager_upload.cpp, mesh_manager_rebuild.cpp,
// mesh_manager_far.cpp, mesh_manager_lifecycle.cpp). Not for public use.

#include "mesh/mesh_manager.hpp"
#include "mesh/mesh_streams.hpp"

#include <chrono>

namespace VoxelEngine {

// A cull box in the form the device speaks (center + half extents), which is the
// one conversion every drawable-bounds call makes. Core-typed all the way down:
// the cull arithmetic (core/world_cull.hpp) is, and so is every caller since the
// mesh layer stopped holding engine boxes.
[[nodiscard]] inline render::Bounds device_bounds(const farlands::Aabb& box) {
    const farlands::Vec3 center = box.position + box.size * 0.5f;
    const farlands::Vec3 half = box.size * 0.5f;
    render::Bounds out;
    out.center[0] = center.x;
    out.center[1] = center.y;
    out.center[2] = center.z;
    out.half_extents[0] = half.x;
    out.half_extents[1] = half.y;
    out.half_extents[2] = half.z;
    return out;
}

// A chunk's own box in chunk-local coordinates: what its instance is culled
// against before either world effect grows it.
[[nodiscard]] inline farlands::Aabb chunk_local_aabb() {
    return farlands::Aabb{{0.0f, 0.0f, 0.0f},
                          {static_cast<float>(CHUNK_WIDTH), static_cast<float>(CHUNK_HEIGHT),
                           static_cast<float>(CHUNK_DEPTH)}};
}

// An untransformed drawable at `origin`, column-major as the device takes it.
inline void drawable_transform(float out[16], const farlands::Vec3& origin) {
    for (int i = 0; i < 16; ++i) out[i] = 0.0f;
    out[0] = 1.0f;
    out[5] = 1.0f;
    out[10] = 1.0f;
    out[15] = 1.0f;
    out[12] = origin.x;
    out[13] = origin.y;
    out[14] = origin.z;
}

// Milliseconds on the monotonic clock, the form the render-stats sweep stamps
// requests with. It used to be the engine's `Time` singleton, which was the one
// engine call left in an otherwise arithmetic-only file.
inline uint64_t steady_now_ms() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

inline constexpr int32_t kGreedyDisableBlockRadius = 16;
// A far-region surface is far larger than a chunk surface. Eight per frame
// (32/4) measured a 2.0 ms upload phase; four per frame took the near-border p95
// from 2.53 to 2.60 ms and the max from 5.00 to 6.29 ms, because the extra chunk
// uploads collided with the outline pass while the regions drained slower.
inline constexpr int32_t kFarRegionUploadDivisor = 4;
inline constexpr int32_t kFarRegionBuildDivisor = 4;
// A merged 8x8 region surface uploads far more vertices than a chunk surface.
// Eight of them in one frame measured 3.34 ms (2.06 ms on the GPU), which is
// the near-border p95's largest single phase. Stop at a wall-clock ceiling and
// leave the rest queued: the regions drain over the next frames instead of
// landing in one frame's critical path.
inline constexpr double kFarRegionUploadBudgetMs = 1.0;
// Coalescing window for far-region rebuilds: cache arrivals within this window
// are batched into a single rebuild instead of one rebuild per arrival.
inline constexpr double kFarRegionDebounceMs = 250.0;

// Floor division (rounds toward negative infinity).
inline int32_t floor_div(int32_t value, int32_t divisor) {
    int32_t q = value / divisor;
    int32_t r = value % divisor;
    if (r != 0 && ((r > 0) != (divisor > 0))) {
        --q;
    }
    return q;
}

// Pack a built mesh into the device's four streams.
ChunkSurfaceStreams pack_vertex_array(const std::vector<Vertex>& vertices,
                                      const std::vector<uint32_t>& indices);

// Worker task: builds a chunk mesh (or partial remesh) on a thread-pool worker
// and pushes the result into the completed-mesh queue. Constructed on the main
// thread by rebuild_rendering_server_mesh; executed by MeshManager::worker.
struct MeshBuildTask : Task {
    ChunkMap* chunk_map;
    ChunkScheduler* chunk_scheduler;
    std::atomic<uint64_t>* async_epoch;
    ChunkRenderData* render_data;
    int32_t chunk_x, chunk_y, chunk_z;
    uint64_t epoch;
    uint64_t mesh_job_serial;
    int32_t player_bx, player_by, player_bz;
    bool smooth_lighting;
    float detail_level = 1.0f;
    uint8_t dirty_subchunks = 0xFF;
    // Partial remeshing: only re-emit the dirty region, carry everything else.
    bool partial = false;
    bool record_quads = false;
    bool greedy_enabled = true;
    // Raw block-level dirty bbox snapshot (inclusive block coords) taken at
    // enqueue. build_mesh_incremental expands it by the AO/light ring itself.
    MeshBuilder::SubChunkBounds dirty_bounds{0, 0, 0, 0, 0, 0};
    bool have_dirty_bounds = false;
    std::vector<CachedQuad> prev_quads;
    MeshLightChecksums prev_light_checksums;

    void execute() override;

    bool high_priority;
};

} // namespace VoxelEngine

#endif // FARLANDS_MESH_MANAGER_INTERNAL_HPP
