#include "mesh/mesh_manager_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_set>

#include "lighting/block_light_region.hpp"

namespace VoxelEngine {

void MeshManager::clear() {
    mesh_queue.clear();
    // The world (or its seed) is going away: the memoised "would be solid"
    // answers described the old one.
    solid_probe_cache_.clear();
    // A new world: the sweep's partial counts describe the old one.
    render_stats_sweep_running_ = false;
    render_stats_sweep_ready_ = false;
    render_stats_sweep_done_ms_ = 0;
    render_stats_sweep_stats_ = WorldRenderStats();
    render_stats_sweep_far_keys_.clear();
    // Stop, drain and free in-flight region uploads while the render device
    // is still up. Without this, an upload finishing after the world reset
    // publishes into a region that no longer exists.
    shutdown_region_uploads();
    for (auto& entry : far_regions) {
        FarRegionRenderData& region = entry.second;
        free_far_region_resources(region);
    }
    far_regions.clear();
    dirty_far_region_keys_.clear();
    {
        std::lock_guard<std::mutex> lock(completed_far_region_meshes_mutex);
        while (!completed_far_region_meshes.empty()) {
            completed_far_region_meshes.pop();
        }
    }
    completed_far_region_mesh_count.store(0, std::memory_order_relaxed);
    active_full_detail_chunks_.clear();
    active_mid_detail_chunks_.clear();
    active_far_detail_chunks_.clear();
    distance_deferred_chunks_.clear();
    far_visibility_keys_.clear();
    far_visibility_cursor_ = 0;
    far_visibility_pending_ = false;
    far_regions_partial_missing_cache_last = 0;
    last_player_chunk_x = INT32_MIN;
    last_player_chunk_y = INT32_MIN;
    last_player_chunk_z = INT32_MIN;
    last_player_block_x = INT32_MIN;
    last_player_block_y = INT32_MIN;
    last_player_block_z = INT32_MIN;
}

void MeshManager::notify_chunk_unloaded(int32_t cx, int32_t cy, int32_t cz, const ChunkRenderData* render_data) {
    if (!render_data || !render_data->far_mesh_cache) {
        return;
    }
    const uint64_t region_key = get_far_region_key(cx, cy, cz);
    auto it = far_regions.find(region_key);
    if (it != far_regions.end()) {
        ensure_far_region_instance(it->second, region_key, false);
        sync_far_region_members_visibility(it->second);
    }
    mark_far_region_dirty_for_chunk(cx, cy, cz, std::shared_ptr<CachedFarChunkMesh>{});
}


void MeshManager::mark_all_chunks_dirty() {
    if (!chunk_map) return;
    // The queue entry is built from the VISITED chunk rather than by calling
    // queue_dirty_chunk(): that would re-look the same chunk up through the
    // LOCKING accessor, a nested shared acquisition on a shard this thread already
    // holds, which SRW answers by blocking forever once a writer is queued on it.
    // Running the walk under lock_all() did not make that safe, only rare (any
    // queued chunk insert is enough). Everything queue_dirty_chunk() needs is
    // already in hand here: the key, the render data, and the far-region flag.
    chunk_map->for_each([&](uint64_t key, const std::unique_ptr<ChunkRenderData>& render_data) {
        if (!render_data) return;
        render_data->is_mesh_dirty = true;
        int32_t cx, cy, cz;
        ChunkMap::decode_chunk_key(key, cx, cy, cz);
        if (render_data->far_mesh_cache) {
            mark_far_region_dirty_for_chunk(cx, cy, cz, render_data->far_mesh_cache);
        }
        mesh_queue.queue_dirty_chunk(key, player_chunk_dist_sq(cx, cy, cz), false);
    });
}

// One chunk a light pass wrote, with the one chunk-map lookup the mark needs:
// queue_dirty_chunk() would resolve the same render data a second time, and a
// single light result marks up to 27 chunks.
void MeshManager::queue_dirty_chunk(int32_t cx, int32_t cy, int32_t cz) {
    if (!chunk_map) return;
    ChunkRenderData* render_data = chunk_map->get_chunk_render_data(cx, cy, cz);
    if (render_data) {
        render_data->is_mesh_dirty = true;
        if (render_data->far_mesh_cache) {
            mark_far_region_dirty_for_chunk(cx, cy, cz, render_data->far_mesh_cache);
        }
    }
    mesh_queue.queue_dirty_chunk(chunk_map->get_chunk_key(cx, cy, cz),
                                 player_chunk_dist_sq(cx, cy, cz), false);
}

void MeshManager::queue_dirty_chunk_fast(int32_t cx, int32_t cy, int32_t cz) {
    if (!chunk_map) return;
    ChunkRenderData* render_data = chunk_map->get_chunk_render_data_fast(cx, cy, cz);
    if (render_data) {
        render_data->is_mesh_dirty = true;
        if (render_data->far_mesh_cache) {
            mark_far_region_dirty_for_chunk(cx, cy, cz, render_data->far_mesh_cache);
        }
    }
    mesh_queue.queue_dirty_chunk(chunk_map->get_chunk_key(cx, cy, cz),
                                 player_chunk_dist_sq(cx, cy, cz), false);
}

void MeshManager::queue_immediate_dirty_chunk(int32_t cx, int32_t cy, int32_t cz) {
    if (!chunk_map) return;
    ChunkRenderData* render_data = chunk_map->get_chunk_render_data(cx, cy, cz);
    if (render_data) {
        render_data->is_mesh_dirty = true;
        if (render_data->far_mesh_cache) {
            mark_far_region_dirty_for_chunk(cx, cy, cz, render_data->far_mesh_cache);
        }
    }
    uint64_t key = chunk_map->get_chunk_key(cx, cy, cz);
    mesh_queue.queue_immediate_dirty_chunk(key, mesh_queue.is_pending(key));
}

void MeshManager::mark_chunk_urgent(int32_t cx, int32_t cy, int32_t cz) {
    if (!chunk_map) return;
    mesh_queue.mark_urgent(chunk_map->get_chunk_key(cx, cy, cz));
}

void MeshManager::queue_light_dirty_chunk(int32_t cx, int32_t cy, int32_t cz) {
    if (!chunk_map) return;
    ChunkRenderData* render_data = chunk_map->get_chunk_render_data(cx, cy, cz);
    if (render_data && render_data->data && render_data->data->is_all_air()) return;  // a light write cannot make sky draw
    if (render_data) {
        render_data->is_mesh_dirty = true;
        render_data->mesh_version++;
        if (render_data->far_mesh_cache) {
            mark_far_region_dirty_for_chunk(cx, cy, cz, render_data->far_mesh_cache);
        }
    }
    mesh_queue.queue_dirty_chunk(chunk_map->get_chunk_key(cx, cy, cz),
                                 player_chunk_dist_sq(cx, cy, cz), false);
}

void MeshManager::mark_chunk_dirty_for_light(int32_t cx, int32_t cy, int32_t cz) {
    queue_light_dirty_chunk(cx, cy, cz);
}

void MeshManager::mark_chunks_dirty_for_light(int32_t center_cx, int32_t center_cy, int32_t center_cz) {
    mark_light_modified_chunks(center_cx, center_cy, center_cz, 0x7FFFFFFu);
}

void MeshManager::mark_light_modified_chunks(int32_t center_cx, int32_t center_cy, int32_t center_cz, uint32_t mask) {
    if (!chunk_map || mask == 0) return;
    for (int32_t dz = -1; dz <= 1; ++dz) {
        for (int32_t dy = -1; dy <= 1; ++dy) {
            for (int32_t dx = -1; dx <= 1; ++dx) {
                if ((mask & BlockLightRegion::slot_bit(dx, dy, dz)) != 0) {
                    queue_light_dirty_chunk(center_cx + dx, center_cy + dy, center_cz + dz);
                }
            }
        }
    }
}

uint32_t MeshManager::pending_mesh_reasons() const {
    uint32_t reasons = 0;
    if (mesh_queue.size() > 0) reasons |= kPendingQueue;
    if (mesh_queue.immediate_size() > 0) reasons |= kPendingImmediate;
    // The incremental far-visibility pass is part of the initial fill too. If it
    // still has members to walk, the world is not quiet even when the mesh queues
    // are empty; the startup latch must not switch back to idle budgets yet.
    if (far_visibility_pending_) reasons |= kPendingFarVisibility;
    for (const auto& entry : far_regions) {
        const FarRegionRenderData& region = entry.second;
        if (region.dirty || region.pending_builds.load(std::memory_order_relaxed) > 0 ||
            region.pending_uploads > 0) {
            reasons |= kPendingFarRegion;
            break;
        }
    }
    if (chunk_scheduler && chunk_scheduler->completed_mesh_count() > 0) {
        reasons |= kPendingCompletedMesh;
    }
    if (completed_far_region_mesh_count.load(std::memory_order_relaxed) > 0) {
        reasons |= kPendingCompletedRegion;
    }
    return reasons;
}

// One chunk's contribution to the render stats. Shared by the one-shot walk
// (the report's first call, before a sweep has completed) and the per-frame
// sweep, so the two cannot disagree about what is counted.
void MeshManager::accumulate_render_stats(uint64_t key, const ChunkRenderData& render_data,
                                          WorldRenderStats& stats,
                                          std::unordered_set<uint64_t>& visible_far_region_keys) const {
    int32_t cx, cy, cz;
    ChunkMap::decode_chunk_key(key, cx, cy, cz);
    if (should_use_far_region_for_chunk(cx, cy, cz)) {
        ++stats.eligible_far_chunks;
        if (render_data.far_mesh_cache) {
            ++stats.cached_far_chunks;
        }
    }

    // The liquid invariant, checked against the live state rather than at
    // upload time (see note_liquid_geometry). Non-zero means water is missing
    // somewhere; liquid_geometry_repairs is how many remeshes that took.
    if (render_data.data && render_data.data->liquid_count() > 0 &&
        render_data.uploaded_solid_vertices > 0 &&
        render_data.uploaded_water_vertices == 0) {
        ++stats.chunks_with_liquid_but_no_water_mesh;
    }

    // Geometry on the GPU that nothing draws: within the render distance, not
    // covered by a far region, and with no instance of its own. The far-region
    // handoff is the only thing that can hide a chunk legitimately, and it
    // does so as a member of an active region — so this should be 0 too.
    if (is_chunk_within_render_distance(cx, cy, cz) &&
        !is_far_region_active_for_chunk(cx, cy, cz) &&
        !render_data.instance().is_valid() &&
        (render_data.uploaded_solid_vertices > 0 || render_data.uploaded_water_vertices > 0)) {
        ++stats.chunks_with_geometry_but_no_instance;
    }

    if (render_data.instance_visible) {
        ++stats.visible_chunk_instances_actual;
        const float uploaded = render_data.uploaded_detail_level;
        if (uploaded >= 0.75f) {
            ++stats.visible_chunk_full;
        } else if (uploaded >= 0.375f) {
            ++stats.visible_chunk_mid;
        } else if (uploaded > 0.0f) {
            ++stats.visible_chunk_far;
        } else {
            ++stats.visible_chunk_detail_unknown;
        }
        const bool region_covered = active_region_contains_chunk(cx, cy, cz);
        if (region_covered) {
            ++stats.visible_chunk_region_overlap;
        }
        if (uploaded > 0.0f && uploaded < 0.375f) {
            const uint64_t region_key = get_far_region_key(cx, cy, cz);
            visible_far_region_keys.insert(region_key);
            const auto region_it = far_regions.find(region_key);
            if (region_it == far_regions.end()) {
                ++stats.visible_far_no_region;
            } else if (region_it->second.active) {
                if (!region_covered) {
                    ++stats.visible_far_active_uncovered;
                }
            } else if (region_it->second.pending_builds.load(std::memory_order_relaxed) > 0) {
                ++stats.visible_far_pending_region;
            } else if (region_it->second.dirty) {
                ++stats.visible_far_debounced_region;
            } else {
                ++stats.visible_far_inactive_region;
            }
        }
        const float target = compute_chunk_detail_level(cx, cy, cz);
        if (uploaded > 0.0f && std::fabs(uploaded - target) > 0.01f) {
            ++stats.visible_chunk_detail_mismatch;
        }
    }

    if (render_data.mesh().is_valid()) {
        ++stats.mesh_rids;
        ++stats.chunk_mesh_rids;
    }
    if (!render_data.instance().is_valid()) {
        return;
    }
    if (!is_chunk_within_render_distance(cx, cy, cz) ||
        is_far_region_active_for_chunk(cx, cy, cz)) {
        return;
    }
    if (render_data.mesh().is_valid()) {
        ++stats.visible_instances;
        ++stats.chunk_instances;
    }
}

// A chunk's membership in an ACTIVE far region WITHOUT the target-detail check:
// a full-detail chunk can still be part of the previous region mesh during the
// debounced handoff, and that is the predicate telling whether the frame can be
// drawing the chunk twice.
bool MeshManager::active_region_contains_chunk(int32_t cx, int32_t cy, int32_t cz) const {
    const auto it = far_regions.find(get_far_region_key(cx, cy, cz));
    if (it == far_regions.end() || !it->second.active) {
        return false;
    }
    const uint64_t key = chunk_map->get_chunk_key(cx, cy, cz);
    const auto& members = it->second.active_chunk_keys;
    return std::find(members.begin(), members.end(), key) != members.end();
}

// What the walk deliberately leaves to the live ledger: far-region meshes and
// instances, and the drain's own counters. Read once per completed sweep.
void MeshManager::apply_render_stats_tail(WorldRenderStats& stats,
                                          const std::unordered_set<uint64_t>& visible_far_region_keys) const {
    const render::RenderDevice* device = render_device();
    for (const auto& entry : far_regions) {
        const FarRegionRenderData& region = entry.second;
        if (region.mesh().is_valid()) {
            ++stats.mesh_rids;
            ++stats.far_region_mesh_rids;
            if (region.active && device != nullptr && device->surface_count(region.mesh()) == 0) {
                ++stats.far_region_meshes_without_surfaces;
            }
        }
        if (region.instance().is_valid() && region.active) {
            ++stats.visible_instances;
            ++stats.far_region_instances;
            stats.active_region_member_chunks += static_cast<int32_t>(region.active_chunk_keys.size());
            for (uint64_t member_key : region.active_chunk_keys) {
                int32_t cx, cy, cz;
                ChunkMap::decode_chunk_key(member_key, cx, cy, cz);
                const float target = compute_chunk_detail_level(cx, cy, cz);
                if (target >= 0.75f) {
                    ++stats.region_member_full;
                } else if (target >= 0.375f) {
                    ++stats.region_member_mid;
                } else if (target > 0.0f) {
                    ++stats.region_member_far;
                } else {
                    ++stats.region_member_unknown;
                }
            }
        }
    }

    stats.visible_far_region_keys = static_cast<int32_t>(visible_far_region_keys.size());
    stats.regions_partial_missing_cache = far_regions_partial_missing_cache_last;
    stats.liquid_geometry_repairs = liquid_geometry_repairs;
    stats.mesh_uploads = mesh_uploads;
    stats.mesh_upload_dedup_skips = mesh_upload_dedup_skips;
    stats.mesh_upload_swallowed_water_changes = mesh_upload_swallowed_water_changes;
    stats.far_region_uploads = far_region_uploads_total;
    stats.far_region_upload_vertices = far_region_upload_vertices_total;
    stats.solid_probe_resident = solid_probe_resident_;
    stats.solid_probe_hits = solid_probe_hits_;
    stats.solid_probe_misses = solid_probe_misses_;
}

WorldRenderStats MeshManager::gather_render_stats() {
    WorldRenderStats stats;
    render_stats_request_ms_ = steady_now_ms();
    if (!chunk_map) {
        return stats;
    }
    if (render_stats_sweep_ready_) {
        // The sweep is the same walk, taken in slices: one frame never pays for
        // all 20k chunks, which is what used to make the panel's own refresh the
        // longest frame in the log. The counters are at most one sweep old.
        stats = render_stats_sweep_stats_;
        stats.solid_probe_resident = solid_probe_resident_;
        stats.solid_probe_hits = solid_probe_hits_;
        stats.solid_probe_misses = solid_probe_misses_;
        return stats;
    }
    std::unordered_set<uint64_t> visible_far_region_keys;
    chunk_map->for_each([this, &stats, &visible_far_region_keys](
                            uint64_t key, const std::unique_ptr<ChunkRenderData>& render_data) {
        if (render_data) {
            accumulate_render_stats(key, *render_data, stats, visible_far_region_keys);
        }
    });
    apply_render_stats_tail(stats, visible_far_region_keys);
    return stats;
}

void MeshManager::advance_render_stats_sweep() {
    if (!chunk_map || render_stats_request_ms_ == 0) {
        return;
    }
    if (steady_now_ms() - render_stats_request_ms_ > kRenderStatsSweepIdleMs) {
        return;
    }
    // One pass per request. Once a pass has reached the end of the map it is the
    // answer to the request that asked for it, and starting it again would only
    // re-walk the same chunks: the sweep used to restart every frame until the
    // idle window closed, which is the ~0.6 ms an open panel paid per frame (see
    // docs/debugging.md section 1, "The performance report").
    if (!render_stats_sweep_running_ &&
        render_stats_sweep_done_ms_ == render_stats_request_ms_) {
        return;
    }
    if (!render_stats_sweep_running_) {
        render_stats_sweep_stats_ = WorldRenderStats();
        render_stats_sweep_far_keys_.clear();
        render_stats_sweep_cursor_ = 0;
        render_stats_sweep_running_ = true;
    }
    chunk_map->for_each_limited_resumable(
        [this](uint64_t key, const std::unique_ptr<ChunkRenderData>& render_data) {
            if (render_data) {
                accumulate_render_stats(key, *render_data, render_stats_sweep_stats_,
                                        render_stats_sweep_far_keys_);
            }
        },
        kRenderStatsSweepChunks, render_stats_sweep_cursor_);
    if (render_stats_sweep_cursor_ == 0) {
        // The cursor wraps to 0 only after the last shard: this sweep is whole.
        apply_render_stats_tail(render_stats_sweep_stats_, render_stats_sweep_far_keys_);
        render_stats_sweep_ready_ = true;
        render_stats_sweep_running_ = false;
        // The stamp the newest request carries: a request that arrived mid-pass is
        // answered by this walk too, so it does not buy a second one.
        render_stats_sweep_done_ms_ = render_stats_request_ms_;
    }
}

int32_t MeshManager::player_chunk_dist_sq(int32_t cx, int32_t /*cy*/, int32_t cz) const {
    if (last_player_chunk_x == INT32_MIN) return 0;
    // Horizontal-only, like every other LOD distance: vertical position must
    // not reorder the rebuild queue or shift a chunk's LOD tier.
    const int64_t dx = static_cast<int64_t>(cx) - last_player_chunk_x;
    const int64_t dz = static_cast<int64_t>(cz) - last_player_chunk_z;
    const int64_t d = dx * dx + dz * dz;
    return d > INT32_MAX ? INT32_MAX : static_cast<int32_t>(d);
}

float MeshManager::compute_chunk_detail_level(int32_t cx, int32_t /*cy*/, int32_t cz) const {
    if (lod_distance <= 0) return 1.0f;
    if (last_player_chunk_x == INT32_MIN) return 1.0f;
    int32_t dx = cx - last_player_chunk_x;
    int32_t dz = cz - last_player_chunk_z;
    // 2D Chebyshev: LOD distance ignores verticality, matching the
    // horizontal-only render distance and lod_shell traversal.
    int32_t dist = std::max(std::abs(dx), std::abs(dz));

    // Tiered LOD, each tier using the same stride-reduction mechanism:
    //   Tier 0 (full res): dist <= lod_distance + 1
    //   Tier 1 (mid):      lod_distance + 2 <= dist <= far_lod_distance + 1
    //   Tier 2 (far):      far_lod_distance + 2 <= dist <= far2_lod_distance + 1
    //   Tier 3 (far2):     dist >= far2_lod_distance + 2, when enabled
    // Each tier keeps a +1 "skirt" ring at its render start (full res at
    // lod_distance+1, mid detail at far_lod_distance+1, far detail at
    // far2_lod_distance+1) so the first reduced ring of a tier always borders
    // a neighbor one detail step finer, preventing T-junction cracks at the
    // transition boundary. The far2 tier only exists when it is strictly
    // beyond the far tier and strictly coarser than it.
    if (dist <= lod_distance + 1) return 1.0f;
    if (dist <= far_lod_distance + 1) return lod_detail_level;
    const bool far2_enabled = far2_lod_distance > far_lod_distance &&
                              far2_lod_detail_level > 0.0f &&
                              far2_lod_detail_level < far_lod_detail_level;
    if (!far2_enabled || dist <= far2_lod_distance + 1) return far_lod_detail_level;
    return far2_lod_detail_level;
}

} // namespace VoxelEngine
