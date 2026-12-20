#ifndef FARLANDS_MESH_MANAGER_HPP
#define FARLANDS_MESH_MANAGER_HPP
#include "core/chunk_map.hpp"
#include "mesh/chunk_render_data.hpp"
#include "core/frustum.hpp"
#include "core/frustum_planes.hpp"
#include "core/world_cull.hpp"
#include "lighting/light_remesh_target.hpp"  // the light pass's remesh sink: keeps Godot out of src/lighting
#include "world/chunk_scheduler.hpp"
#include "mesh/mesh_queue.hpp"
#include "mesh/mesh_builder.hpp"
#include "core/thread_pool.hpp"
#include "core/performance_timer.hpp"
#include "render/world_render_stats.hpp"
#include "render/render_device.hpp"
#include "mesh/mesh_pending_stats.hpp"
#include "mesh/mesh_far_holes.hpp"
#include "mesh/mesh_far_region.hpp"
#include "mesh/mesh_surface_materials.hpp"
#include "mesh/region_cull_report.hpp"
#include "mesh/region_upload_channel.hpp"
#include "core/base_types.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <cstdint>
#include <mutex>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// The engine types this header still names are named, not included. Everything
// below is declared with a const reference, a pointer or a return value, so an
// incomplete type is enough and no `godot_cpp` header enters the build of this
// header: the queue, the worker dispatch, the rebuild decision, the far-hole
// diagnostic and the region spike all compile and link with no engine in the
// link. Every one of those calls happens in one file, mesh_manager_binding.cpp:
// it resolves the materials, converts the camera into `FarHoleCamera` and turns
// the spike's `RegionSpikeStats` into a Dictionary. No other file in this family
// names the engine.
namespace godot {
class Dictionary;
class ShaderMaterial;
struct Projection;
struct Transform3D;
struct Vector2;
struct Vector3;
template <class T> class Ref;
} // namespace godot

namespace VoxelEngine {

class MeshManager : public LightRemeshTarget {
public:
    // The device every chunk render call goes through. The mesh manager does not own
    // it: the node that owns the scenario creates and installs it (`ChunkManager::_enter_tree`),
    // which is the fallback -- a backend cannot exist without a world to draw.
    void set_render_device(render::RenderDevice* device) { device_ = device; }
    [[nodiscard]] render::RenderDevice* render_device() const {
        return device_ != nullptr ? device_ : render::installed_device();
    }
    void set_chunk_map(ChunkMap* cm) { chunk_map = cm; }
    void set_chunk_scheduler(ChunkScheduler* cs) { chunk_scheduler = cs; }
    void set_thread_pool(ThreadPool* tp) { thread_pool = tp; }
    void set_performance_timer(PerformanceTimer* pt) { perf_timer = pt; }
    void set_async_epoch(std::atomic<uint64_t>* ae) { async_epoch = ae; }

    void set_player_chunk(int32_t cx, int32_t cy, int32_t cz);
    // Incremental far-region visibility refresh: processes a bounded slice of the
    // regions whose members' far/full visibility can change as the player moves.
    // The old full walk over every region and every active member cost ~2.4 ms
    // on the crossing frame, twice (set_player_chunk and reprioritize).
    void process_far_region_visibility(double budget_ms);

    // SPIKE (env FARLANDS_REGION_SPIKE=<regions>): the far-region worker
    // snapshots each member chunk one at a time under its own shard lock and
    // meshes the snapshot at far detail with a throwaway builder, so the read is
    // measured under live streaming and the data path is proven before any
    // region-source rewrite. Never uploads or touches the visible mesh.
    void region_snapshot_spike(const std::vector<uint64_t>& chunk_keys, float detail_level,
                               bool smooth_lighting);
    // The numbers the spike accumulated, engine-free; the engine's Dictionary of
    // them is built in mesh_manager_binding.cpp with the same keys as before.
    RegionSpikeStats region_spike_stats() const;
    godot::Dictionary get_region_spike_stats() const;

    void set_player_block(int32_t bx, int32_t by, int32_t bz) {
        last_player_block_x = bx;
        last_player_block_y = by;
        last_player_block_z = bz;
    }

    void set_mesh_render_distance(int32_t rd) { mesh_render_distance = rd; }

    // The Shaders menu's two geometry effects are vertex shaders, so the engine
    // decides what to draw from boxes that describe where the world was before
    // the shader moved it: a chunk the bend pulls into view is culled anyway,
    // and the far field has a hole in it, and the ground the curve sinks below
    // the frustum is thrown away with it. These are the compensation, one setter
    // per effect (each knob is one the world materials carry, pushed here by
    // shader_overlay.gd as well as to the shader) and one per-frame call that
    // grows every resident chunk's and far region's cull box by how far the two
    // of them could move it. With both off it does nothing at all.
    void set_world_bend(bool enabled, float amount, float radius, float rise);
    void set_world_horizon(bool enabled, float radius);
    void update_world_cull(const farlands::Vec3& camera_position);

    // The queue drain and the upload, with the two materials already resolved to
    // device handles (mesh/mesh_surface_materials.hpp).
    void process_completed_meshes(uint64_t epoch, double budget_ms, int32_t max_uploads,
                                   const MeshSurfaceMaterials& materials);
    // The engine's side of the same call: resolves the two ShaderMaterials into
    // handles and forwards. mesh_manager_binding.cpp is the only file that touches
    // a material object.
    void process_completed_meshes(uint64_t epoch, double budget_ms, int32_t max_uploads,
                                   const godot::Ref<godot::ShaderMaterial>& material,
                                   const godot::Ref<godot::ShaderMaterial>& water_material);

    void rebuild_rendering_server_mesh(int32_t chunk_x, int32_t chunk_y, int32_t chunk_z, uint64_t epoch,
                                         ChunkRenderData* render_data,
                                         ChunkRenderData* d_x_neg,
                                         ChunkRenderData* d_x_pos,
                                         ChunkRenderData* d_y_neg,
                                         ChunkRenderData* d_y_pos,
                                         ChunkRenderData* d_z_neg,
                                         ChunkRenderData* d_z_pos);
    void rebuild_chunk_mesh(int32_t chunk_x, int32_t chunk_y, int32_t chunk_z, uint64_t epoch);
    void rebuild_all_meshes_with_neighbors(uint64_t epoch);
    void queue_dirty_chunk(int32_t cx, int32_t cy, int32_t cz);
    // Same as queue_dirty_chunk but uses the caller-held shard lock (must hold
    // the lock covering cx/cy/cz before calling; never acquires its own).
    void queue_dirty_chunk_fast(int32_t cx, int32_t cy, int32_t cz);
    void queue_immediate_dirty_chunk(int32_t cx, int32_t cy, int32_t cz);
    // Invariant check run on every applied mesh: a chunk whose data holds liquid
    // must have liquid geometry on the GPU. Repairs (one remesh per mesh_version)
    // and counts the case where it does not. See mesh_manager_upload.cpp.
    void note_liquid_geometry(int32_t cx, int32_t cy, int32_t cz, ChunkRenderData& render_data);
    void mark_chunk_urgent(int32_t cx, int32_t cy, int32_t cz);
    void reprioritize(int32_t player_cx, int32_t player_cy, int32_t player_cz, const Frustum* frustum = nullptr);
    void mark_chunks_dirty_for_light(int32_t center_cx, int32_t center_cy, int32_t center_cz) override;
    // One chunk, for a light pass that reports exactly which chunks it wrote.
    void mark_chunk_dirty_for_light(int32_t cx, int32_t cy, int32_t cz) override;
    // A light pass's 27-bit modified mask (BlockLightRegion::slot_bit layout,
    // relative to the center): only the chunks it wrote, one chunk-map lookup
    // each instead of the two the per-chunk form spends.
    void mark_light_modified_chunks(int32_t center_cx, int32_t center_cy, int32_t center_cz, uint32_t mask);
    void process_queue(int32_t max_immediate, int32_t max_rebuilds, double budget_ms);
    // Chunks parked because a build was already in flight when they popped;
    // requeued once each when the pending count reaches zero. Main-thread only.
    void drain_in_flight_waiters();
    // Puts last frame's lock-deferred rebuilds back on the dirty queue. Called
    // at the top of process_queue; see deferred_lookup_chunks_.
    void requeue_deferred_lookups();
    void notify_chunk_unloaded(int32_t cx, int32_t cy, int32_t cz, const ChunkRenderData* render_data);
    void clear();
    // Waits out region uploads that are already on the pool and frees the RIDs
    // they were building. Called on the way out while the RenderingServer is
    // still alive, so a worker can never wake up against a dead singleton.
    void shutdown_region_uploads();
    size_t size() const { return mesh_queue.size(); }
    size_t visible_pending_chunk_mesh_count() const { return mesh_queue.visible_pending_count(); }
    PendingLodSplit visible_pending_lod_split() const {
        return mesh_queue.visible_pending_split(lod_distance, far_lod_distance);
    }
    PendingFarGeometry pending_far_geometry() const;
    // The camera engine-free (mesh/mesh_far_holes.hpp): the two overloads below
    // convert and forward, and are the only ones that name an engine type.
    VisibleFarHoles visible_far_holes(const FarHoleCamera& camera) const;
    VisibleFarHoles visible_far_holes(const godot::Vector3& eye) const;
    VisibleFarHoles visible_far_holes(const godot::Transform3D& camera,
                                      const godot::Projection& projection,
                                      const godot::Vector2& viewport) const;
    int32_t last_rebuild_budget() const { return last_rebuild_budget_; }
    int64_t queue_stop_counts_view() const { return mesh_queue.stop_counts_view(); }
    int64_t queue_stop_counts_backlog() const { return mesh_queue.stop_counts_backlog(); }
    int64_t queue_builds() const { return mesh_queue.builds(); }
    int64_t queue_rejects() const { return mesh_queue.rejects(); }
    bool erase_urgent(uint64_t key) { return mesh_queue.erase_urgent(key); }

    void set_smooth_lighting(bool enabled) { smooth_lighting_enabled = enabled; }
    bool is_smooth_lighting_enabled() const { return smooth_lighting_enabled; }
    void mark_all_chunks_dirty();
    // Why the world still counts as unsettled, one bit per reason: 0 is "quiet".
    // has_pending_mesh_work() is exactly "reasons != 0", so the two cannot
    // disagree, and a probe can name the reason instead of inferring it from the
    // chunk heaps - which hold only one of the six.
    enum PendingMeshReason : std::uint8_t {
        kPendingQueue = 1u << 0,           // dirty_mesh_queue + backlog_queue
        kPendingImmediate = 1u << 1,       // immediate_dirty_mesh_queue (not in size())
        kPendingFarVisibility = 1u << 2,   // the incremental far-visibility walk
        kPendingFarRegion = 1u << 3,       // a far region dirty, building or uploading
        kPendingCompletedMesh = 1u << 4,   // completed chunk meshes awaiting upload
        kPendingCompletedRegion = 1u << 5, // completed far-region meshes awaiting upload
    };
    // Why a queue pop did or did not become a mesh build. The tail's drain is
    // mostly pops that rebuild_rendering_server_mesh answers without building
    // (a version already accounted for, a buried chunk, a build already in
    // flight), so this is the count that says whether skipping them earlier can
    // buy anything. Main-thread only: every field is written from the queue
    // callback, never from a worker.
    struct MeshPopOutcomes {
        uint64_t callbacks = 0;    // rebuild_chunk_mesh entries (the queue path)
        uint64_t total = 0;        // rebuild_rendering_server_mesh entries
        uint64_t missing = 0;      // no render data (chunk no longer resident)
        uint64_t no_pipeline = 0;  // pool/scheduler/map gone (shutdown)
        uint64_t distance = 0;     // beyond render distance + 2
        uint64_t clean = 0;        // own and neighbour versions already built
        uint64_t air = 0;          // all-air chunk: resources freed, no build
        uint64_t buried = 0;       // fully solid and enclosed: no build
        uint64_t in_flight = 0;    // a build is already running for it
        uint64_t built = 0;        // handed to the thread pool
    };
    [[nodiscard]] const MeshPopOutcomes& mesh_pop_outcomes() const { return mesh_pop_outcomes_; }
    [[nodiscard]] uint32_t pending_mesh_reasons() const;
    [[nodiscard]] bool has_pending_mesh_work() const { return pending_mesh_reasons() != 0; }
    [[nodiscard]] uint64_t solid_probe_hits() const { return solid_probe_hits_; }
    [[nodiscard]] uint64_t solid_probe_misses() const { return solid_probe_misses_; }
    [[nodiscard]] uint64_t solid_probe_resident() const { return solid_probe_resident_; }
    WorldRenderStats gather_render_stats();
    // One-shot diagnostic for the region cull question (RegionCullReport):
    // per-tier member/vertex counts split by whether each member's own chunk
    // box passes the frame's frustum planes.
    [[nodiscard]] RegionCullReport measure_region_cull(const farlands::frustum::Planes& planes) const;
    // Keeps that walk out of the report's 2 s refresh: while something is asking
    // for the report, each frame walks at most kRenderStatsSweepChunks chunks with
    // the cursor-resumable map walk and publishes the finished sweep, so no single
    // frame pays for all 20k chunks. gather_render_stats() then returns the last completed sweep.
    void advance_render_stats_sweep();

    // Optional predicate: "would the chunk at (cx, cy, cz) be entirely solid
    // if generated?" Used by buried-chunk culling to treat ungenerated
    // underground neighbors as opaque instead of rendering box walls into
    // the void. Set by the engine controller; may be null.
    void set_chunk_would_be_solid_fn(std::function<bool(int32_t, int32_t, int32_t)> fn) {
        chunk_would_be_solid_fn_ = std::move(fn);
        // A new predicate means a new world (or a new seed): every memoised
        // answer was for the old one.
        solid_probe_cache_.clear();
    }

    void set_lod_distance(int32_t d) { lod_distance = d; }
    int32_t get_lod_distance() const { return lod_distance; }
    void set_lod_detail_level(float l) { lod_detail_level = l; }
    float get_lod_detail_level() const { return lod_detail_level; }
    void set_far_lod_distance(int32_t d) { far_lod_distance = d; }
    int32_t get_far_lod_distance() const { return far_lod_distance; }
    void set_far_lod_detail_level(float l) { far_lod_detail_level = l; }
    float get_far_lod_detail_level() const { return far_lod_detail_level; }
    // The far-merge tuning the rd-96 sweep settled on, as overridable startup
    // knobs: `region_size_xz` is the chunk span one far region concatenates,
    // `lod0_min_distance` the Chebyshev distance past which full-detail chunks
    // merge too. Call before streaming starts -- the region key grid is baked
    // from the size, so a mid-run change would orphan live regions.
    void set_far_merge_tuning(int32_t region_size_xz, int32_t lod0_min_distance) {
        if (region_size_xz >= 1 && lod0_min_distance >= 0) {
            far_region_size_xz_ = region_size_xz;
            lod0_region_min_distance_ = lod0_min_distance;
        }
    }
    [[nodiscard]] int32_t far_region_size_xz() const { return far_region_size_xz_; }
    [[nodiscard]] int32_t lod0_region_min_distance() const { return lod0_region_min_distance_; }

private:
    render::RenderDevice* device_ = nullptr;
    struct CompletedRegionMesh {
        uint64_t region_key = 0;
        uint64_t epoch = 0;
        uint64_t revision = 0;
        ChunkSurfaceStreams mesh_data;
        ChunkSurfaceStreams water_mesh_data;
        std::vector<uint64_t> member_chunk_keys;
        // Hash of the source keys and their child content hashes. Equal means
        // the region mesh already on the GPU has the same geometry.
        uint64_t content_hash = 0;
    };

    bool queue_far_region_upload(FarRegionRenderData& region, CompletedRegionMesh& completed,
                                 uint64_t region_key, std::vector<uint64_t> previous_members,
                                 const MeshSurfaceMaterials& materials);
    // `budget_ms` is a wall-clock ceiling on this frame's part of the work, and it
    // is the same one the region *builds* are given (kFarRegionUploadBudgetMs):
    // since the upload runs on the frame thread, a count alone would let a
    // backlog of merged region surfaces land in one frame's critical path.
    void process_completed_region_uploads(uint64_t epoch, int32_t max_uploads, double budget_ms);
    bool pop_completed_region_upload(CompletedRegionUpload& out);
    void discard_region_upload_completions();

    void hide_chunk_instance(ChunkRenderData* render_data);
    void show_chunk_instance(ChunkRenderData* render_data, int32_t cx, int32_t cy, int32_t cz);
    void process_completed_region_meshes(uint64_t epoch, int32_t max_uploads, double budget_ms,
                                         const MeshSurfaceMaterials& materials);

    // The world's two geometry effects and the frustum.
    // `cull_for` is the box an instance should be culled against; `cull_apply`
    // pushes one and remembers how far it was grown. The slack the refresh
    // leaves is what makes a refresh per camera block rather than per frame safe.
    farlands::Aabb cull_for(const farlands::Aabb& local_aabb, const farlands::Vec3& origin) const;
    // The chunk and far-region form: the arithmetic, pushed through the device as
    // a drawable's bounds.
    void cull_apply_drawable(render::DrawableHandle instance, farlands::Vec2& remembered,
                             const farlands::Aabb& local_aabb, const farlands::Vec3& origin);
    void refresh_world_cull_region(FarRegionRenderData& region, uint64_t region_key);
    void process_far_region_queue(int32_t max_rebuilds, double budget_ms);
    void mark_far_region_dirty_for_chunk(int32_t cx, int32_t cy, int32_t cz,
                                         const std::shared_ptr<CachedFarChunkMesh>& cache);
    void request_far_region_visibility_refresh();
    // A publish or dirty mark names its region; only a player-chunk crossing
    // still owes the full walk, where every region's eligibility can flip.
    void request_far_region_visibility_for(uint64_t region_key);
    // One region's slice of the walk, resumable through the region's cursors;
    // false means the budget ran out mid-region.
    bool process_far_region_visibility_one(uint64_t region_key,
                                           std::chrono::steady_clock::time_point start,
                                           double budget_ms);
    // Conservative test for the full walk: could any member of this region's
    // chunk box have flipped its eligibility since the region was last synced?
    // A straddle of any distance shell -- or any change to the inputs the
    // region recorded -- forces the walk; anything else recomputes answers the
    // last sync already wrote.
    bool far_region_visibility_may_have_flipped(const FarRegionRenderData& region,
                                                uint64_t region_key) const;
    bool should_use_far_region_for_chunk(int32_t cx, int32_t cy, int32_t cz) const;
    // The reprioritize sweep's full-detail handoff: crossing
    // kLod0RegionMinDistance changes whether a far region draws the chunk, so
    // the side that loses coverage queues the work that restores it. Returns
    // true when it queued a chunk rebuild.
    bool queue_lod0_region_handoff(int32_t cx, int32_t cy, int32_t cz);
    bool is_chunk_within_render_distance(int32_t cx, int32_t cy, int32_t cz) const;

    // gather_render_stats()'s walk, split so the one-shot path and the sweep
    // share one definition of what a chunk contributes.
    void accumulate_render_stats(uint64_t key, const ChunkRenderData& render_data,
                                 WorldRenderStats& stats,
                                 std::unordered_set<uint64_t>& visible_far_region_keys) const;
    bool active_region_contains_chunk(int32_t cx, int32_t cy, int32_t cz) const;
    void apply_render_stats_tail(WorldRenderStats& stats,
                                 const std::unordered_set<uint64_t>& visible_far_region_keys) const;
    WorldRenderStats render_stats_sweep_stats_;
    std::unordered_set<uint64_t> render_stats_sweep_far_keys_;
    size_t render_stats_sweep_cursor_ = 0;
    bool render_stats_sweep_running_ = false;
    bool render_stats_sweep_ready_ = false;
    // Last time a caller asked for the report; the sweep stops shortly after, so a
    // closed panel costs nothing.
    uint64_t render_stats_request_ms_ = 0;
    // The request stamp the last completed pass answered. A pass is not started
    // again for a request it already covers: restarting inside the idle window is
    // what made an open panel pay a sweep's walk (1200 chunks) on every frame for
    // three seconds instead of the three frames the walk takes.
    uint64_t render_stats_sweep_done_ms_ = 0;
    static constexpr size_t kRenderStatsSweepChunks = 1200;
    static constexpr uint64_t kRenderStatsSweepIdleMs = 3000;
    uint64_t get_far_region_key(int32_t cx, int32_t cy, int32_t cz) const;
    bool is_far_region_active_for_chunk(int32_t cx, int32_t cy, int32_t cz) const;
    void sync_far_region_members_visibility(FarRegionRenderData& region);
    void sync_far_region_member(FarRegionRenderData& region, uint64_t chunk_key);
    void sync_visibility_extra_member(uint64_t chunk_key);
    void ensure_far_region_instance(FarRegionRenderData& region, uint64_t region_key, bool visible);
    void free_far_region_resources(FarRegionRenderData& region);

    // One chunk of a light mark, with the mark's single chunk-map lookup.
    void queue_light_dirty_chunk(int32_t cx, int32_t cy, int32_t cz);

    ChunkMap* chunk_map = nullptr;
    ChunkScheduler* chunk_scheduler = nullptr;
    ThreadPool* thread_pool = nullptr;
    PerformanceTimer* perf_timer = nullptr;
    std::atomic<uint64_t>* async_epoch = nullptr;
    // The culling state for both of the world's geometry effects: the knobs, the
    // camera they were last worked out at, and whether a refresh is owed
    // regardless (a knob changed, or an effect was just switched off).
    WorldBendParams world_bend;
    WorldHorizonParams world_horizon;
    farlands::Vec3 cull_camera{};
    bool cull_owed = true;
    bool cull_on = false;
    MeshQueue mesh_queue;
    int32_t last_player_chunk_x = INT32_MIN;
    int32_t last_player_chunk_y = INT32_MIN;
    int32_t last_player_chunk_z = INT32_MIN;
    int32_t last_player_block_x = INT32_MIN;
    int32_t last_player_block_y = INT32_MIN;
    int32_t last_player_block_z = INT32_MIN;
    int32_t mesh_render_distance = 0;
    bool smooth_lighting_enabled = false;
    int32_t lod_distance = 0;
    float lod_detail_level = 0.5f;
    // Third LOD tier (identical stride-reduction mechanism to the mid tier):
    // render start far_lod_distance, detail far_lod_detail_level.
    int32_t far_lod_distance = 16;
    float far_lod_detail_level = 0.25f;
    std::unordered_map<uint64_t, FarRegionRenderData> far_regions;
    std::vector<uint64_t> far_visibility_keys_;
    // Regions a publish or dirty mark named; drained before the full walk.
    std::unordered_set<uint64_t> far_visibility_hot_;
    // Pop found pending_mesh_builds > 0: the chunk waits here, off the queues,
    // until the build lands. See mesh_manager_rebuild.cpp's in-flight check.
    std::unordered_set<uint64_t> in_flight_waiters_;
    size_t far_visibility_cursor_ = 0;
    bool far_visibility_pending_ = false;
    std::unordered_set<uint64_t> active_full_detail_chunks_;
    // Chunks currently built at the mid tier, used to remesh mid->far
    // downgrades that fall outside the reprioritize transition shells.
    std::unordered_set<uint64_t> active_mid_detail_chunks_;
    // Chunks currently built at the far detail tier. Tracked so the active-set
    // sweep can detect far→mid upgrades that are missed by the shell scans.
    std::unordered_set<uint64_t> active_far_detail_chunks_;
    std::queue<CompletedRegionMesh> completed_far_region_meshes;
    mutable std::mutex completed_far_region_meshes_mutex;
    std::atomic<int32_t> completed_far_region_mesh_count{0};
    // Shared with the upload task, so a worker finishing after the manager is
    // torn down still has somewhere safe to deposit its RID.
    std::shared_ptr<RegionUploadChannel> region_upload_channel = std::make_shared<RegionUploadChannel>();
    int32_t far_regions_partial_missing_cache_last = 0;
    // Chunks remeshed because their data held liquid while the GPU held no liquid
    // geometry for them. Main-thread only (upload path).
    int32_t liquid_geometry_repairs = 0;
    MeshPopOutcomes mesh_pop_outcomes_;
    // Rebuilds whose neighborhood lookup deferred because a shard had a writer
    // queued (try_lock_neighborhood). Re-queued at the next process_queue, so a
    // deferral costs one frame of latency instead of the multi-ms SRW stall a
    // blocking shared acquisition pays behind a light pass. Main-thread only.
    std::vector<uint64_t> deferred_lookup_chunks_;
    // Consecutive try-lock failures across all rebuilds; past the cap the next
    // lookup takes the blocking path so sustained writer saturation cannot
    // starve the queue. Any successful lookup resets it.
    int32_t lookup_defer_streak_ = 0;
    static constexpr int32_t kLookupDeferFallback = 64;
    // Upload bookkeeping, cumulative (upload path, main thread):
    //   uploads   — meshes handed to the RenderingServer
    //   skips     — uploads the content hash judged unchanged
    //   swallowed — skips where the WATER mesh differed anyway, i.e. the change
    //               the user could not see. Must stay 0: the hash covers both
    //               surfaces precisely so a liquid-only change is never skipped.
    int32_t mesh_uploads = 0;
    int32_t mesh_upload_dedup_skips = 0;
    int32_t mesh_upload_swallowed_water_changes = 0;
    // Far-region upload volume, cumulative (upload path, main thread). Counted
    // here rather than derived from the live RIDs: a region re-uploads its whole
    // merged surface on every rebuild, so the number of queued surfaces and
    // their vertices is the volume a coalescing window has to reduce.
    uint64_t far_region_uploads_total = 0;
    uint64_t far_region_upload_vertices_total = 0;
    // One size for every tier: the key grid must not change with detail level
    // or a chunk crossing lod_distance would jump regions and rebuild twice.
    // The rd-96 fly sweep (RegionCullReport + 1s stats) put the optimum at
    // 2x2: 8x8 drew ~12% of merged verts off-frustum, 4x4 ~5%, 2x2 ~2%, and
    // unmerged (1x1) paid ~1 ms/frame in draw calls for ~0.08 ms of GPU.
    // Draw calls are cheaper than vertex shading on the measured GPU, so the
    // smallest region that still merges wins. These are the measured defaults;
    // set_far_merge_tuning overrides them at startup for other hardware.
    static constexpr int32_t kFarRegionSizeXZ = 2;
    // Full-detail chunks at least this many chunks (Chebyshev, same metric as
    // compute_chunk_detail_level) from the player join far regions too: past
    // this range their detail is sub-pixel, and the region concatenates the
    // same meshes, so only the draw count changes. Inside it chunks keep
    // their own instances so edits and close-up views stay per-chunk. The
    // same sweep peaked at 8 with 2x2 regions: lower merges chunks big enough
    // on screen that the AABB waste beats the saved draws, higher leaves
    // draws on the table for ~2% culling gain.
    static constexpr int32_t kLod0RegionMinDistance = 8;
    int32_t far_region_size_xz_ = kFarRegionSizeXZ;
    int32_t lod0_region_min_distance_ = kLod0RegionMinDistance;

    float compute_chunk_detail_level(int32_t cx, int32_t cy, int32_t cz) const;

    std::function<bool(int32_t, int32_t, int32_t)> chunk_would_be_solid_fn_;
    // Memo for chunk_would_be_solid_fn_. The predicate is deterministic for a
    // world seed and is asked the same frontier coordinates over and over as the
    // world streams in; one sample cost ~25 us on the main thread and the probes
    // were 91% of the mesh queue's time (1.07 s of 1.18 s in the fill probe).
    // Main-thread only: read and written by the queue drain. Reaching the limit
    // drops everything rather than tracking recency, because a re-probe is
    // merely slower, never wrong.
    //
    // Measured: 8k -> 64k moved nothing (the tail's buried test stayed 0.78-0.85 s
    // over 5.5k pops), so the 0.15 ms a pop is not memo misses and the limit stays
    // where the fill's first profile put it.
    std::unordered_map<uint64_t, uint8_t> solid_probe_cache_;
    static constexpr size_t kSolidProbeCacheLimit = 8192;
    // Where the six neighbour tests of a buried pop resolve. Main-thread only, like
    // the memo: the drain writes, the report reads. `resident` is a loaded chunk
    // answering from its cached flag; hits and misses are the ungenerated-neighbour
    // predicate, and the split says whether its 25 us sample is being reused at all.
    uint64_t solid_probe_hits_ = 0;
    uint64_t solid_probe_misses_ = 0;
    uint64_t solid_probe_resident_ = 0;
    // The rebuild cap the last process_queue() ran under (8 gameplay, 64 once
    // the load settles). Exposed so the fill probe can tell a tail paced by the
    // cap from one paced by the queue budget.
    int32_t last_rebuild_budget_ = 0;
};

} // namespace VoxelEngine

#endif // FARLANDS_MESH_MANAGER_HPP
