#include "world/chunk_world.hpp"

#include "mesh/mesh_manager.hpp"
#include "lighting/light_propagator.hpp"
#include "lighting/block_light_region.hpp"
#include "worldgen/chunk_generator.hpp"
#include "mesh/chunk_boundary_dirty.hpp"
#include "core/crc32.hpp"
#include "world/chunk_world_install_budget.hpp"

namespace VoxelEngine {

namespace {

// Times one stage branch of the completion drain into the install profile.
// The lap lands on scope exit, so every `continue` in the branch is covered;
// with the profile off it takes no clock reading at all.
class ScopedStageLap {
public:
    ScopedStageLap(InstallProfile& profile, InstallProfile::Phase phase, const bool& empty)
        : profile_(profile), phase_(phase), empty_(empty), on_(InstallProfile::enabled()) {
        if (on_) start_ = std::chrono::steady_clock::now();
    }
    ~ScopedStageLap() {
        if (on_) profile_.lap_elapsed(phase_, empty_, start_);
    }
    ScopedStageLap(const ScopedStageLap&) = delete;
    ScopedStageLap& operator=(const ScopedStageLap&) = delete;

private:
    InstallProfile& profile_;
    InstallProfile::Phase phase_;
    const bool& empty_;
    bool on_;
    std::chrono::steady_clock::time_point start_{};
};

} // namespace

// Main-thread half of ChunkWorld — see chunk_world_generate.cpp for the
// worker-side generation closure.
int32_t ChunkWorld::process_completed_chunks(uint64_t epoch, double budget_ms, int32_t max_installs, int32_t max_lighting, int32_t max_dirties, int32_t player_cx, int32_t player_cy, int32_t player_cz, int32_t render_distance) {
    // Hand finished cache regions to the pool before the empty fast path: a
    // fill's last region would otherwise sit in RAM until the next install.
    terrain_cache.tick(thread_pool);

    // Fast path: skip the loop entirely if nothing is pending and the scheduler is empty.
    if (pending_chunk_lighting.empty() && pending_chunk_dirty_mesh.empty() && pending_chunk_installs.empty() &&
        chunk_scheduler.completed_chunk_count() == 0) {
        return 0;
    }

    int32_t dynamic_max_installs = max_installs;
    int32_t dynamic_max_lighting = max_lighting;
    int32_t dynamic_max_dirty = max_dirties;

    const double effective_budget_ms = effective_completion_budget_ms(
        chunk_scheduler.generating_count(), chunk_scheduler.completed_chunk_count(),
        pending_chunk_lighting.size(), pending_chunk_dirty_mesh.size(), budget_ms);

    auto start_time = std::chrono::high_resolution_clock::now();
    int32_t installs_this_frame = 0;
    int32_t lights_this_frame = 0;
    int32_t dirties_this_frame = 0;
    int32_t installed_count = 0;

    while (true) {
        auto current_time = std::chrono::high_resolution_clock::now();
        double elapsed_ms = std::chrono::duration<double, std::milli>(current_time - start_time).count();
        if (elapsed_ms >= effective_budget_ms) break;

        // Poll completed light propagations (fire-and-forget worker results)
        // Fast-path: skip mutex entirely when queue is empty (atomic counter check)
        if (chunk_scheduler.completed_light_count() != 0) {
            // A completed pass exists only for a chunk with an emitter or a shade
            // flag, so the result drain belongs to the real bucket by construction.
            bool light_results_real = false;
            ScopedStageLap light_results_lap(install_profile_, InstallProfile::StageResults, light_results_real);
            CompletedLightPropagation completed;
            // Bound the drain: unpolled results wait for the next frame.
            while (chunk_scheduler.poll_completed_light_propagation(completed)) {
                if (completed.epoch != epoch) continue;
                if (mesh_manager) {
                    // Only the chunks the worker's pass actually WROTE (a 27-bit
                    // 3x3x3, see BlockLightRegion::slot_bit). The batched form
                    // resolves each written chunk's render data once; the per-bit
                    // form resolved it twice (the version bump, then the queue).
                    mesh_manager->mark_light_modified_chunks(
                        completed.chunk_x, completed.chunk_y, completed.chunk_z, completed.modified_mask);
                }
                pending_chunk_dirty_mesh.push_back({completed.chunk_x, completed.chunk_y, completed.chunk_z, completed.epoch});
                if (std::chrono::duration<double, std::milli>(
                        std::chrono::high_resolution_clock::now() - start_time).count()
                    >= effective_budget_ms) break;
            }
        }

        if (lights_this_frame < dynamic_max_lighting && !pending_chunk_lighting.empty()) {
            PendingChunkStage stage = pending_chunk_lighting.front();
            pending_chunk_lighting.pop_front();
            lights_this_frame++;
            bool light_stage_empty = true;
            ScopedStageLap light_stage_lap(install_profile_, InstallProfile::StageLight, light_stage_empty);

            if (stage.epoch != epoch) {
                continue;
            }

            uint64_t key = chunk_map.get_chunk_key(stage.chunk_x, stage.chunk_y, stage.chunk_z);
            if (light_propagated_chunks.find(key) != light_propagated_chunks.end()) {
                continue;
            }

            const LightBandIndex::Flags light_band =
                light_band_index.query(stage.chunk_x, stage.chunk_y, stage.chunk_z);
            bool took_fire_and_forget = false;
            if (!light_band.any()) {
                // Nothing in the 3x3x3 can contribute light. The old gate paid
                // a 27-chunk walk for this answer; the event index answers it in
                // nine column lookups, and this path never takes the 28-key lock.
                auto lock = chunk_map.lock_chunk(stage.chunk_x, stage.chunk_y, stage.chunk_z);
                ChunkData* center = chunk_map.get_chunk_data_fast(stage.chunk_x, stage.chunk_y, stage.chunk_z);
                if (center == nullptr) continue;
                // NOLINTNEXTLINE(clang-analyzer-deadcode.DeadStores) - the lap reads it in its destructor
                light_stage_empty = center->is_all_air();
                light_propagated_chunks.insert(key);
                pending_chunk_dirty_mesh.push_back({stage.chunk_x, stage.chunk_y, stage.chunk_z, stage.epoch});
                continue;
            }

            {
                uint64_t keys[28];
                keys[0] = key;
                int idx = 1;
                for (int dz = -1; dz <= 1; dz++)
                    for (int dy = -1; dy <= 1; dy++)
                        for (int dx = -1; dx <= 1; dx++)
                            keys[idx++] = chunk_map.get_chunk_key(stage.chunk_x + dx, stage.chunk_y + dy, stage.chunk_z + dz);
                // SHARED, not exclusive: everything below this line only READS the
                // map (it checks presence and asks 27 neighbours for their emissive
                // count and their shade flag). Taking the exclusive lock here made
                // every chunk install on
                // the main thread an exclusive writer of up to 28 shards for a
                // read-only question, which is what starved the readers that show up
                // as 100 ms lock waits. The propagation itself — the only real
                // writer — takes its own exclusive lock in the worker below, and the
                // `propagate_block_light_region` fallback is called outside this
                // scope, so it is not a nested exclusive acquisition.
                auto lock = chunk_map.lock_keys(keys);
                if (!chunk_map.contains_fast(key)) continue;
                uint64_t present[28];
                int present_count = 0;
                present[present_count++] = key;

                light_propagated_chunks.insert(key);

                // The event index already says which channels are present; this
                // walk only collects the resident keys the worker will lock and
                // the profile's empty hint.
                for (int dz = -1; dz <= 1; dz++) {
                    for (int dy = -1; dy <= 1; dy++) {
                        for (int dx = -1; dx <= 1; dx++) {
                            ChunkData* n = chunk_map.get_chunk_data_fast(stage.chunk_x + dx, stage.chunk_y + dy, stage.chunk_z + dz);
                            if (n == nullptr) continue;
                            // NOLINTNEXTLINE(clang-analyzer-deadcode.DeadStores) - read by the lap's destructor
                            if (dx == 0 && dy == 0 && dz == 0) light_stage_empty = n->is_all_air();
                            present[present_count++] = chunk_map.get_chunk_key(stage.chunk_x + dx, stage.chunk_y + dy, stage.chunk_z + dz);
                        }
                    }
                }

                // Both passes need the same exclusive band, so they share one -- but
                // only when there is something for one of them to do. Taking a
                // 27-shard EXCLUSIVE band for a chunk that walks nothing is the
                // shape that starved readers behind the light workers before, and a
                // plain chunk is the common case while streaming: with no emitter
                // and no shade in the band the chunk falls through to the dirty-mesh
                // queue below and takes no band at all.
                if (thread_pool) {
                    took_fire_and_forget = true;
                    int32_t cx = stage.chunk_x;
                    int32_t cy = stage.chunk_y;
                    int32_t cz = stage.chunk_z;
                    const bool any_emissive = light_band.emissive;
                    const bool any_sky_shade = light_band.shade;
                    thread_pool->fire_and_forget([this, cx, cy, cz, epoch, any_emissive, any_sky_shade, present, present_count]() {
                        uint32_t modified = 0;
                        uint32_t source_count = 0;
                        uint64_t block_clear_ns = 0, block_collect_ns = 0, block_propagate_ns = 0;
                        uint64_t block_ns = 0, sky_ns = 0;
                        const auto elapsed_ns = [](const auto& from, const auto& to) {
                            return static_cast<uint64_t>(
                                std::chrono::duration_cast<std::chrono::nanoseconds>(to - from).count());
                        };
                        const bool profile = light_profile_.enabled();
                        const auto t_lock_start = std::chrono::steady_clock::now();
                        {
                            // Lock only what the gate found resident; the pass touches
                            // nothing outside this grid, so an unlocked chunk is safe.
                            std::vector<uint64_t> locked(present, present + present_count);
                            auto wlock = chunk_map.lock_keys_exclusive(locked);
                            const auto t_acquired = std::chrono::steady_clock::now();
                            const auto t_block_start = std::chrono::steady_clock::now();
                            ChunkData* region_grid[3][3][3] = {};
                            for (int dz = -1; dz <= 1; dz++)
                                for (int dy = -1; dy <= 1; dy++)
                                    for (int dx = -1; dx <= 1; dx++) {
                                        const uint64_t nk = chunk_map.get_chunk_key(cx + dx, cy + dy, cz + dz);
                                        for (int i = 0; i < present_count; ++i) {
                                            if (present[i] != nk) continue;
                                            region_grid[dx + 1][dy + 1][dz + 1] = chunk_map.get_chunk_data_fast(cx + dx, cy + dy, cz + dz);
                                            break;
                                        }
                                    }
                            if (any_emissive) {
                                BlockLightRegion light_region(region_grid);
                                std::vector<EmissiveSource> sources;
                                // Only what this arriving chunk's own blocks can reach: the
                                // chunk and its six faces. A chunk is 32 wide and light
                                // travels 15, so wiping the edge and corner slots too was
                                // rebuilding four fifths of the pass to land exactly where
                                // it started (11.3 -> 5.3 ms measured, one emitter a chunk).
                                // Cleared before the collect because the collect asks which
                                // slots the wipe took, and told `already_cleared` because
                                // clearing a second time inside the propagation costs half
                                // of the whole pass.
                                light_region.clear_block_light_affected();
                                const auto t_cleared = std::chrono::steady_clock::now();
                                light_region.collect_emissive_sources(sources, /*only_cleared=*/true);
                                const auto t_collected = std::chrono::steady_clock::now();
                                light_region.propagate_additive(sources, /*already_cleared=*/true);
                                const auto t_block_end = std::chrono::steady_clock::now();
                                block_clear_ns = elapsed_ns(t_block_start, t_cleared);
                                block_collect_ns = elapsed_ns(t_cleared, t_collected);
                                block_propagate_ns = elapsed_ns(t_collected, t_block_end);
                                block_ns = elapsed_ns(t_block_start, t_block_end);
                                source_count = static_cast<uint32_t>(sources.size());
                                // What this pass actually CHANGED, for the main thread to
                                // mark meshes from. Marking the whole 3x3x3 instead — which
                                // is what it used to do — queued 27 rebuilds per arriving
                                // chunk, for light that over daylight terrain had not moved
                                // at all; that is why loading a built-up world cost more
                                // than building it.
                                modified = light_region.modified_mask();
                            }
                            const auto t_sky_start = std::chrono::steady_clock::now();
                            if (light_propagator != nullptr && any_sky_shade) {
                                // Additive only: no wipe, no rebuild. The arriving
                                // chunk's own scan is the source of truth for its cells
                                // and only its shade and its border planes can be beaten
                                // by a neighbour, so an open chunk walks nothing.
                                modified |= light_propagator->scatter_sky_light_region_locked(cx, cy, cz, region_grid);
                            }
                            const auto t_end = std::chrono::steady_clock::now();
                            sky_ns = elapsed_ns(t_sky_start, t_end);
                            if (profile) {
                                light_profile_.record_pass({
                                    block_ns, block_clear_ns, block_collect_ns, block_propagate_ns,
                                    sky_ns, source_count, modified, any_emissive, any_sky_shade});
                                light_profile_.record_band(elapsed_ns(t_lock_start, t_acquired),
                                                           elapsed_ns(t_acquired, t_end));
                            }
                        }
                        chunk_scheduler.push_completed_light_propagation({cx, cy, cz, epoch, modified});
                    }, PoolTaskClass::Light);
                } else {
                    pending_chunk_dirty_mesh.push_back({stage.chunk_x, stage.chunk_y, stage.chunk_z, stage.epoch});
                }
            }

            if (!took_fire_and_forget && light_propagator && light_band.any()) {
                if (light_band.emissive) {
                    light_propagator->propagate_block_light_region(stage.chunk_x, stage.chunk_y, stage.chunk_z);
                }
                if (light_band.shade) {
                    // No worker pool (tests, standalone tools): the same additive pass,
                    // taking its own band and marking the meshes it changed.
                    light_propagator->scatter_sky_light_region(stage.chunk_x, stage.chunk_y, stage.chunk_z);
                }
            }

            continue;
        }

        if (dirties_this_frame < dynamic_max_dirty && !pending_chunk_dirty_mesh.empty()) {
            PendingChunkStage stage = pending_chunk_dirty_mesh.front();
            pending_chunk_dirty_mesh.pop_front();
            dirties_this_frame++;
            bool dirty_stage_empty = true;
            ScopedStageLap dirty_stage_lap(install_profile_, InstallProfile::StageDirty, dirty_stage_empty);

            if (stage.epoch != epoch) {
                continue;
            }

            uint64_t key = chunk_map.get_chunk_key(stage.chunk_x, stage.chunk_y, stage.chunk_z);
            {
                // Batch-lock the chunk + its 6 neighbors
                uint64_t neighbor_keys[7] = {
                    key,
                    chunk_map.get_chunk_key(stage.chunk_x - 1, stage.chunk_y,     stage.chunk_z    ),
                    chunk_map.get_chunk_key(stage.chunk_x + 1, stage.chunk_y,     stage.chunk_z    ),
                    chunk_map.get_chunk_key(stage.chunk_x,     stage.chunk_y - 1, stage.chunk_z    ),
                    chunk_map.get_chunk_key(stage.chunk_x,     stage.chunk_y + 1, stage.chunk_z    ),
                    chunk_map.get_chunk_key(stage.chunk_x,     stage.chunk_y,     stage.chunk_z - 1),
                    chunk_map.get_chunk_key(stage.chunk_x,     stage.chunk_y,     stage.chunk_z + 1)
                };
                // Array overload, not a std::vector: this runs per installed chunk,
                // and the vector allocated on every call.
                auto lock = chunk_map.lock_keys(neighbor_keys);
                if (!chunk_map.contains_fast(key)) continue;

                if (mesh_manager) {
                    ChunkData* installed_chunk = chunk_map.get_chunk_data_fast(stage.chunk_x, stage.chunk_y, stage.chunk_z);
                    // NOLINTNEXTLINE(clang-analyzer-deadcode.DeadStores) - read by the lap's destructor
                    if (installed_chunk) dirty_stage_empty = installed_chunk->is_all_air();
                    if (installed_chunk && !installed_chunk->is_all_air()) mesh_manager->queue_dirty_chunk_fast(stage.chunk_x, stage.chunk_y, stage.chunk_z);
                    if (installed_chunk) {
                        ChunkData* neighbor = nullptr;
                        
                        neighbor = chunk_map.get_chunk_data_fast(stage.chunk_x - 1, stage.chunk_y, stage.chunk_z);
                        if (should_dirty_neighbor(neighbor, FaceDirection::Left, installed_chunk)) {
                            mesh_manager->queue_dirty_chunk_fast(stage.chunk_x - 1, stage.chunk_y,     stage.chunk_z);
                        }
                        
                        neighbor = chunk_map.get_chunk_data_fast(stage.chunk_x + 1, stage.chunk_y, stage.chunk_z);
                        if (should_dirty_neighbor(neighbor, FaceDirection::Right, installed_chunk)) {
                            mesh_manager->queue_dirty_chunk_fast(stage.chunk_x + 1, stage.chunk_y,     stage.chunk_z);
                        }
                        
                        neighbor = chunk_map.get_chunk_data_fast(stage.chunk_x, stage.chunk_y - 1, stage.chunk_z);
                        if (should_dirty_neighbor(neighbor, FaceDirection::Bottom, installed_chunk)) {
                            mesh_manager->queue_dirty_chunk_fast(stage.chunk_x,     stage.chunk_y - 1, stage.chunk_z);
                        }
                        
                        neighbor = chunk_map.get_chunk_data_fast(stage.chunk_x, stage.chunk_y + 1, stage.chunk_z);
                        if (should_dirty_neighbor(neighbor, FaceDirection::Top, installed_chunk)) {
                            mesh_manager->queue_dirty_chunk_fast(stage.chunk_x,     stage.chunk_y + 1, stage.chunk_z);
                        }
                        
                        neighbor = chunk_map.get_chunk_data_fast(stage.chunk_x, stage.chunk_y, stage.chunk_z - 1);
                        if (should_dirty_neighbor(neighbor, FaceDirection::Back, installed_chunk)) {
                            mesh_manager->queue_dirty_chunk_fast(stage.chunk_x,     stage.chunk_y,     stage.chunk_z - 1);
                        }
                        
                        neighbor = chunk_map.get_chunk_data_fast(stage.chunk_x, stage.chunk_y, stage.chunk_z + 1);
                        if (should_dirty_neighbor(neighbor, FaceDirection::Front, installed_chunk)) {
                            mesh_manager->queue_dirty_chunk_fast(stage.chunk_x,     stage.chunk_y,     stage.chunk_z + 1);
                        }
                    }
                }
            }
            continue;
        }

        if (installs_this_frame < dynamic_max_installs) {
            install_profile_.begin();
            if (pending_chunk_installs.empty()) {
                CompletedChunk completed;
                if (chunk_scheduler.poll_completed_chunk(completed)) {
                    if (completed.chunk_data) {
                        pending_chunk_installs.push_back(std::move(completed));
                    } else {
                        chunk_scheduler.release_claim(chunk_map.get_chunk_key(
                            completed.chunk_x, completed.chunk_y, completed.chunk_z));
                    }
                }
            }

            if (pending_chunk_installs.empty()) {
                break;
            }

            CompletedChunk completed = std::move(pending_chunk_installs.front());
            pending_chunk_installs.pop_front();
            installs_this_frame++;
            const bool empty_hint = !completed.chunk_data || completed.chunk_data->is_all_air();
            install_profile_.lap(InstallProfile::Poll, empty_hint);

            uint64_t key = chunk_map.get_chunk_key(completed.chunk_x, completed.chunk_y, completed.chunk_z);

            // Both drops release the generation claim: a finished chunk is not
            // resident yet, so its key stays claimed until install (see
            // ChunkScheduler::release_claim).
            if (completed.epoch != epoch || chunk_map.contains(key)) {
                chunk_scheduler.release_claim(key);
                continue;
            }

            // Read BEFORE the move below hands the data to the chunk: after it,
            // completed.chunk_data is null and this would be a null dereference.
            const bool has_blocks = completed.chunk_data && !completed.chunk_data->is_all_air();
            install_profile_.lap(InstallProfile::Prepare, !has_blocks);

            auto render_data = std::make_unique<ChunkRenderData>();
            render_data->data = std::move(completed.chunk_data);
            render_data->is_mesh_dirty = true;
            // Moved into the map, not copied: this pointer stays valid, so the
            // neighbour fan-out needs neither the self shard nor a map lookup.
            ChunkData* installed_data = render_data->data.get();
            install_profile_.lap(InstallProfile::Data, !has_blocks);
            // NOTE: mesh_rid and instance_rid are created lazily in MeshManager
            // when a chunk actually needs a visible mesh. This avoids creating
            // 83,000+ Godot resources for invisible chunks.

apply_pending_placements(key, completed.chunk_x, completed.chunk_y, completed.chunk_z, *render_data);
apply_vegetation_placements(key, completed.chunk_x, completed.chunk_y, completed.chunk_z, *render_data);
            install_profile_.lap(InstallProfile::Placements, !has_blocks);

            chunk_map.insert(key, std::move(render_data));
            generation_path_profile_.installed(completed.path_id);
            if (installed_data != nullptr) {
                light_band_index.set_chunk(completed.chunk_x, completed.chunk_y, completed.chunk_z,
                                           installed_data->get_emissive_count() > 0,
                                           installed_data->has_sky_shade());
            }
            // Resident now: anything may generate it again.
            chunk_scheduler.release_claim(key);
            install_profile_.lap(InstallProfile::Insert, !has_blocks);

            // The generation chain seeds itself from installs: one listener call
            // per chunk, on this thread, AFTER the chunk is resident (so the
            // listener's own lookups see it). The chain decides from `has_blocks`
            // whether to propagate horizontally — an all-air chunk has no surface
            // to spread from, and chasing neighbours through pure sky is the
            // ocean-of-nothing case the ring walk already covers more cheaply.
            if (install_listener) {
                install_listener(completed.chunk_x, completed.chunk_y,
                                 completed.chunk_z, has_blocks);
            }
            install_profile_.lap(InstallProfile::Listener, !has_blocks);

if (mesh_manager) {
    // Newly loaded chunk may provide boundary data that changes neighbor meshes.
    // Queue dirtied neighbor chunks for remesh so they don't retain holes where
    // boundary faces were skipped at first build (when this chunk was missing).
    const int32_t ncx = completed.chunk_x;
    const int32_t ncy = completed.chunk_y;
    const int32_t ncz = completed.chunk_z;
    uint64_t neighbor_keys[6] = {
        chunk_map.get_chunk_key(ncx - 1, ncy,     ncz    ),
        chunk_map.get_chunk_key(ncx + 1, ncy,     ncz    ),
        chunk_map.get_chunk_key(ncx,     ncy - 1, ncz    ),
        chunk_map.get_chunk_key(ncx,     ncy + 1, ncz    ),
        chunk_map.get_chunk_key(ncx,     ncy,     ncz - 1),
        chunk_map.get_chunk_key(ncx,     ncy,     ncz + 1)
    };
    auto lock = chunk_map.lock_keys(neighbor_keys);
    if (installed_data) {
        const int32_t kOff[6][3] = {
            {-1, 0, 0}, {1, 0, 0},
            {0,-1, 0}, {0, 1, 0},
            {0, 0,-1}, {0, 0, 1}
        };
        const FaceDirection kDirs[6] = {
            FaceDirection::Left, FaceDirection::Right,
            FaceDirection::Bottom, FaceDirection::Top,
            FaceDirection::Back, FaceDirection::Front
        };
        for (int i = 0; i < 6; ++i) {
            ChunkData* neighbor = chunk_map.get_chunk_data_fast(
                ncx + kOff[i][0], ncy + kOff[i][1], ncz + kOff[i][2]);
            if (should_dirty_neighbor(neighbor, kDirs[i], installed_data)) {
                mesh_manager->queue_dirty_chunk_fast(
                    ncx + kOff[i][0], ncy + kOff[i][1], ncz + kOff[i][2]);
            }
        }
    }
}

if (light_propagator) {
light_propagator->try_fixup_chunk(key, completed.chunk_x, completed.chunk_y, completed.chunk_z);
}

            const int32_t dx = completed.chunk_x - player_cx;
            const int32_t dy = completed.chunk_y - player_cy;
            const int32_t dz = completed.chunk_z - player_cz;
            if (player_cx != INT32_MIN && player_cy != INT32_MIN && player_cz != INT32_MIN &&
                std::abs(dx) <= 1 && std::abs(dy) <= 1 && std::abs(dz) <= 1) {
                if (mesh_manager) {
                    mesh_manager->mark_chunk_urgent(completed.chunk_x, completed.chunk_y, completed.chunk_z);
                }
            }

            pending_chunk_lighting.push_back({completed.chunk_x, completed.chunk_y, completed.chunk_z, completed.epoch});
            install_profile_.lap(InstallProfile::Tail, !has_blocks);

            installed_count++;
            continue;
        }

        break;
    }

    drain_cross_boundary_and_prune(player_cx, player_cy, player_cz, render_distance);

    return installed_count;
}

} // namespace VoxelEngine
