// Light half of the completion drain: the completed-pass result poll and the
// pending-lighting stage, split out of chunk_world.cpp to stay under the caps.
#include "world/chunk_world.hpp"

#include "world/chunk_world_completion_internal.hpp"
#include "mesh/mesh_manager.hpp"
#include "lighting/light_propagator.hpp"
#include "lighting/block_light_region.hpp"

#include <chrono>
#include <cstdint>
#include <vector>

namespace VoxelEngine {

void ChunkWorld::drain_completed_light_results(CompletionDrainState& drain) {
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
            if (completed.epoch != drain.epoch) continue;
            if (light_propagator != nullptr) {
                for (int32_t dz = -1; dz <= 1; ++dz)
                    for (int32_t dy = -1; dy <= 1; ++dy)
                        for (int32_t dx = -1; dx <= 1; ++dx)
                            if ((completed.modified_mask & BlockLightRegion::slot_bit(dx, dy, dz)) != 0) {
                                light_propagator->queue_sky_seam(completed.chunk_x + dx, completed.chunk_y + dy,
                                                                 completed.chunk_z + dz);
                            }
            }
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
                    std::chrono::high_resolution_clock::now() - drain.start).count()
                >= drain.budget_ms) break;
        }
    }
}

bool ChunkWorld::stage_pending_light(CompletionDrainState& drain) {
    if (drain.lights_this_frame >= drain.dynamic_max_lighting || pending_chunk_lighting.empty()) {
        return false;
    }
    auto& lights_this_frame = drain.lights_this_frame;
    const uint64_t epoch = drain.epoch;

    PendingChunkStage stage = pending_chunk_lighting.front();
    pending_chunk_lighting.pop_front();
    lights_this_frame++;
    bool light_stage_empty = true;
    ScopedStageLap light_stage_lap(install_profile_, InstallProfile::StageLight, light_stage_empty);

    if (stage.epoch != epoch) {
        return true;
    }

    uint64_t key = chunk_map.get_chunk_key(stage.chunk_x, stage.chunk_y, stage.chunk_z);
    if (light_propagated_chunks.find(key) != light_propagated_chunks.end()) {
        return true;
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
        if (center == nullptr) return true;
        // NOLINTNEXTLINE(clang-analyzer-deadcode.DeadStores) - the lap reads it in its destructor
        light_stage_empty = center->is_all_air();
        light_propagated_chunks.insert(key);
        pending_chunk_dirty_mesh.push_back({stage.chunk_x, stage.chunk_y, stage.chunk_z, stage.epoch});
        return true;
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
        if (!chunk_map.contains_fast(key)) return true;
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

    return true;
}

} // namespace VoxelEngine
