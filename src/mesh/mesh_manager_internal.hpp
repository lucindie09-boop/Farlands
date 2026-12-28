#ifndef FARLANDS_MESH_MANAGER_INTERNAL_HPP
#define FARLANDS_MESH_MANAGER_INTERNAL_HPP

// Internal header shared by the MeshManager translation units (mesh_manager.cpp,
// mesh_manager_worker.cpp, mesh_manager_upload.cpp, mesh_manager_rebuild.cpp,
// mesh_manager_far.cpp, mesh_manager_lifecycle.cpp, mesh_manager_rebuild_queue.cpp). Not for public use.

#include "mesh/mesh_manager.hpp"
#include "mesh/mesh_streams.hpp"
#include "mesh/far2_lod.hpp"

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
// A merged region surface uploads far more vertices than a chunk surface.
// Eight of them in one frame measured 3.34 ms (2.06 ms on the GPU), which is
// the near-border p95's largest single phase. Stop at a wall-clock ceiling and
// leave the rest queued: the regions drain over the next frames instead of
// landing in one frame's critical path.
inline constexpr double kFarRegionUploadBudgetMs = 1.0;
// Coalescing window for far-region rebuilds: cache arrivals within this window
// are batched into a single rebuild instead of one rebuild per arrival.
inline constexpr double kFarRegionDebounceMs = 250.0;

// The stages a rebuild's slow-log can blame, in the order the perf report lists them.
// Evidence only: a run already says a frame overran its mesh budget inside rebuilds
// (V1's `[slow-queue]` line, `MeshQueueOverhead`), and every one of these is timed
// inside a rebuild already, so naming the one that took the time costs nothing new.
struct RebuildStage {
    TimerID id;
    const char* name;
};
inline constexpr RebuildStage kRebuildStages[] = {
    {TimerID::MeshPopLookup, "lookup"},
    {TimerID::MeshPopEarly, "early"},
    {TimerID::MeshPopBuried, "buried"},
    {TimerID::MeshPopBuriedProbes, "probes"},
    {TimerID::MeshPopBuriedFrees, "frees"},
    {TimerID::MeshPopBuriedRest, "buried-rest"},
    {TimerID::MeshPopRequeue, "requeue"},
    {TimerID::MeshPopDetail, "detail"},
    {TimerID::MeshPopConstruct, "construct"},
    {TimerID::MeshPopFarMark, "far-mark"},
    {TimerID::MeshPopBuriedFarMark, "buried-far-mark"},
};
inline constexpr int32_t kRebuildStageCount =
    static_cast<int32_t>(sizeof(kRebuildStages) / sizeof(kRebuildStages[0]));

// A rebuild slower than this is one a frame felt: eight times the 0.0094 ms mean the
// slow-frame run measured, and inside the 0.2 to 1.06 ms band that run's outlier
// frames showed, so it catches the outliers without printing the ordinary ones.
inline constexpr double kSlowRebuildMs = 0.5;
// A stage under this is noise inside a total of a millisecond.
inline constexpr double kSlowRebuildStageMs = 0.05;
// More than a run's outliers, and far short of one line per rebuild.
inline constexpr int64_t kSlowRebuildPrintCap = 200;

// Where a rebuild sat inside the frame's mesh work.
//
// The slow log could say what a rebuild waited for but not *when* it ran, and that was
// the open question between the two engines: the same rebuild costs a V1 frame 23 ms and
// the other engine nothing, and one reading of that is that V1 drifts the queue pass into the
// part of the frame where a stall is felt. Evidence only, main thread only -- the queue
// is drained from WorldUpdater::update, and nothing in the engine reads these back.
//
// "Frame start" here means the start of the frame's mesh phase, not the start of the
// frame: the mesh phase sits at a fixed offset from the present in each engine, so the
// comparison between them stays valid, while an absolute offset from present would need a
// hook in each engine's frame loop.
namespace rebuild_timing {

inline std::chrono::steady_clock::time_point g_frame_start{};
inline int64_t g_frame_tick = 0;

// Called once per queue pass, before the early return: a pass that spends nothing still
// begins a frame, and the next rebuild's offset has to be measured from it.
inline void frame_begin() {
    g_frame_start = std::chrono::steady_clock::now();
    ++g_frame_tick;
}

// Milliseconds from the last frame_begin(); 0 before the first pass of the run.
[[nodiscard]] inline double offset_ms() {
    if (g_frame_tick == 0) return 0.0;
    return std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - g_frame_start).count();
}

[[nodiscard]] inline int64_t frame_tick() { return g_frame_tick; }

} // namespace rebuild_timing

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
