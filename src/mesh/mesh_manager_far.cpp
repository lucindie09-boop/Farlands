#include "mesh/mesh_manager_internal.hpp"

#include <algorithm>

namespace VoxelEngine {
bool MeshManager::is_chunk_within_render_distance(int32_t cx, int32_t /*cy*/, int32_t cz) const {
    if (mesh_render_distance <= 0 || last_player_chunk_x == INT32_MIN) {
        return true;
    }
    const int32_t dx = cx - last_player_chunk_x;
    const int32_t dz = cz - last_player_chunk_z;
    // Horizontal-only: no vertical render distance, so chunks stay visible
    // however far above or below the player they are.
    return (dx * dx + dz * dz) <= (mesh_render_distance * mesh_render_distance);
}

bool MeshManager::should_use_far_region_for_chunk(int32_t cx, int32_t cy, int32_t cz) const {
    if (!is_chunk_within_render_distance(cx, cy, cz)) {
        return false;
    }
    if (compute_chunk_detail_level(cx, cy, cz) < 1.0f) {
        return true;
    }
    // Full-detail chunks merge into regions as well once they are far enough
    // out that the detail is sub-pixel (see kLod0RegionMinDistance).
    if (last_player_chunk_x == INT32_MIN) {
        return false;
    }
    const int32_t dx = std::abs(cx - last_player_chunk_x);
    const int32_t dz = std::abs(cz - last_player_chunk_z);
    // 2D like the rest of the LOD ladder: height alone must not push a
    // chunk into (or out of) the far-merge region.
    //
    // The merge distance is floored at the full-detail tier's own edge:
    // lod0_region_min_distance_ was tuned (12) while lod_distance defaulted
    // to 6, where the clause never fired because no full-detail chunk
    // reached it. Raise lod_distance past it and full-detail chunks in the
    // (lod0_min, lod_distance + 1] ring silently rendered through the
    // coarse region mesh -- LOD territory inside the LOD distance. Chunks
    // past lod_distance + 1 are already reduced-detail and eligible above,
    // so the floor changes nothing for them.
    return std::max(dx, dz) >
           std::max(lod0_region_min_distance_, lod_distance + 1);
}

void MeshManager::maybe_auto_far_merge_tuning() {
    // The compiled defaults are the rd-96 sweep's answer, but no settings path
    // reaches past 64 (the codec clamps there), and the A/B went the other way
    // at every reachable distance -- 4x4 regions with the lod0 merge at 12 cut
    // wall at rd 32-48 and still won at 64 once the region queue stopped
    // scanning its whole map. Pick once, on the first render-distance call,
    // and only while no region exists to orphan and nobody passed explicit
    // tuning. Above 64 the rd-96 answer stands, for a clamp that lifts.
    constexpr int32_t kAutoMaxDistance = 64;
    constexpr int32_t kAutoRegionSizeXZ = 4;
    constexpr int32_t kAutoLod0Distance = 12;
    if (far_merge_tuning_explicit_ || !far_regions.empty() || mesh_render_distance <= 0) {
        return;
    }
    if (mesh_render_distance <= kAutoMaxDistance) {
        far_region_size_xz_ = kAutoRegionSizeXZ;
        lod0_region_min_distance_ = kAutoLod0Distance;
    }
}

int32_t MeshManager::active_far_region_draws() const {
    int32_t draws = 0;
    for (const auto& entry : far_regions) {
        if (entry.second.active && entry.second.instance().is_valid()) {
            ++draws;
        }
    }
    return draws;
}

int32_t MeshManager::far_region_source_total() const {
    int32_t sources = 0;
    for (const auto& entry : far_regions) {
        sources += static_cast<int32_t>(entry.second.far_sources.size());
    }
    return sources;
}

int32_t MeshManager::visible_chunk_instance_count() {
    if (!chunk_map) {
        return 0;
    }
    int32_t visible = 0;
    chunk_map->for_each([&](uint64_t, const std::unique_ptr<ChunkRenderData>& render_data) {
        if (render_data && render_data->instance_visible && render_data->instance().is_valid()) {
            ++visible;
        }
    });
    return visible;
}

uint64_t MeshManager::get_far_region_key(int32_t cx, int32_t cy, int32_t cz) const {
    if (!chunk_map) {
        return 0;
    }
    // One size for every tier (kFarRegionSizeXZ): the grid must not change with
    // detail level or a chunk crossing lod_distance would jump regions.
    const int32_t region_size = far_region_size_xz_;
    const int32_t rx = floor_div(cx, region_size);
    const int32_t rz = floor_div(cz, region_size);
    return chunk_map->get_chunk_key(rx, cy, rz);
}

bool MeshManager::is_far_region_active_for_chunk(int32_t cx, int32_t cy, int32_t cz) const {
    if (!should_use_far_region_for_chunk(cx, cy, cz)) {
        return false;
    }
    const uint64_t chunk_key = chunk_map ? chunk_map->get_chunk_key(cx, cy, cz) : 0;
    const auto it = far_regions.find(get_far_region_key(cx, cy, cz));
    if (it == far_regions.end() || !it->second.active) {
        return false;
    }
    const auto& members = it->second.active_chunk_keys;
    return std::find(members.begin(), members.end(), chunk_key) != members.end();
}

void MeshManager::free_far_region_resources(FarRegionRenderData& region) {
    if (render::RenderDevice* device = render_device()) {
        if (region.instance().is_valid()) {
            device->destroy_drawable(region.instance());
            region.set_instance(render::DrawableHandle());
        }
        if (region.mesh().is_valid()) {
            device->destroy_mesh(region.mesh());
            region.set_mesh(render::MeshHandle());
        }
    }
    // Invalidate any upload still in flight: it must not publish its mesh into
    // a region whose resources (and members) were just released.
    ++region.revision;
    region.active = false;
    region.uploaded_content_hash = 0;
    region.member_sync_cursor = 0;
    region.member_sync_pending = false;
    // far_sources is membership, not a GPU resource: it must survive a region
    // dropping below two sources, or the next cache would replace the previous
    // one and the region could never accumulate enough to build again. The
    // whole map is destroyed by far_regions.clear() on a world reset.
}

void MeshManager::ensure_far_region_instance(FarRegionRenderData& region, uint64_t region_key, bool visible) {
    render::RenderDevice* device = render_device();
    if (device == nullptr) {
        region.active = false;
        return;
    }
    if (!visible || !region.mesh().is_valid()) {
        if (region.instance().is_valid()) {
            device->set_drawable_visible(region.instance(), false);
        }
        region.active = false;
        return;
    }

    if (!region.instance().is_valid()) {
        int32_t rx, ry, rz;
        ChunkMap::decode_chunk_key(region_key, rx, ry, rz);

        region.set_instance(device->create_drawable());
        device->set_drawable_mesh(region.instance(), region.mesh());
        device->set_drawable_cast_shadows(region.instance(), false);
        const farlands::Aabb region_aabb{{0.0f, 0.0f, 0.0f},
                                         {static_cast<float>(region.region_size_xz * CHUNK_WIDTH),
                                          static_cast<float>(CHUNK_HEIGHT),
                                          static_cast<float>(region.region_size_xz * CHUNK_DEPTH)}};
        const farlands::Vec3 region_origin(
            static_cast<float>(rx * region.region_size_xz * CHUNK_WIDTH),
            static_cast<float>(ry * CHUNK_HEIGHT),
            static_cast<float>(rz * region.region_size_xz * CHUNK_DEPTH));
        // A far region is one instance covering a block of chunks, so it has the
        // same culling problem over a much wider box - and the same fix.
        cull_apply_drawable(region.instance(), region.cull_growth, region_aabb, region_origin);

        // The scenario belongs to the device, which sets it when a drawable is
        // created and re-points the live ones when the world changes.
        float transform[16];
        drawable_transform(transform, region_origin);
        device->set_drawable_transform(region.instance(), transform);
    }

    device->set_drawable_visible(region.instance(), true);
    region.active = true;
}


bool MeshManager::queue_lod0_region_handoff(int32_t cx, int32_t cy, int32_t cz) {
    ChunkRenderData* render_data = chunk_map->get_chunk_render_data(cx, cy, cz);
    if (!render_data) {
        return false;
    }
    const bool wants_region = should_use_far_region_for_chunk(cx, cy, cz);
    // Outbound needs one rebuild so the upload can stash the CPU streams as the
    // region's source; inbound only drops the source -- the chunk's own GPU
    // mesh never left, so the region rebuild alone restores the individual draw.
    if (wants_region && !render_data->far_mesh_cache && !render_data->is_mesh_dirty) {
        render_data->is_mesh_dirty = true;
        render_data->mesh_version++;
        queue_dirty_chunk(cx, cy, cz);
        return true;
    }
    if (!wants_region && render_data->far_mesh_cache) {
        render_data->far_mesh_cache.reset();
        mark_far_region_dirty_for_chunk(cx, cy, cz, render_data->far_mesh_cache);
    }
    return false;
}

void MeshManager::mark_far_region_dirty_for_chunk(int32_t cx, int32_t cy, int32_t cz,
                                                  const std::shared_ptr<CachedFarChunkMesh>& cache) {
    // Debounce: record when the region became dirty and bump the revision.
    // process_far_region_queue skips regions marked recently so a burst of
    // child-cache arrivals (initial streaming) coalesces into one rebuild
    // instead of one rebuild per child.
    const uint64_t region_key = get_far_region_key(cx, cy, cz);
    FarRegionRenderData& region = far_regions[region_key];
    const uint64_t chunk_key = chunk_map ? chunk_map->get_chunk_key(cx, cy, cz) : 0;
    // The only place that learns a far cache appeared, changed or went away.
    // The scheduler reads this map instead of rescanning all 64 chunks of the
    // region, which cost ~3 ms on a crossing frame.
    if (cache && should_use_far_region_for_chunk(cx, cy, cz)) {
        region.far_sources[chunk_key] = cache;
    } else {
        region.far_sources.erase(chunk_key);
    }
    region.last_dirty_at = std::chrono::steady_clock::now();
    region.dirty = true;
    dirty_far_region_keys_.insert(region_key);
    ++region.revision;

    // A far chunk that is not in a region's current mesh has no merged draw
    // covering it yet: its own instance is the only thing on screen. Waiting
    // 250 ms for the debounce means a whole newly-far shell draws individually.
    // Build this region on the next mesh-queue pass instead. Inactive regions
    // count as missing: there is no mesh at all to wait for.
    //
    // The reverse handoff is just as urgent: a chunk that has promoted back to
    // full detail is still in the region mesh until that mesh is rebuilt, and
    // its own full-detail instance is already visible. Leaving it for the
    // debounce draws the same chunk twice for 250 ms.
    // A dirty mark changes this region's sources, not its members' coverage:
    // active_chunk_keys only moves at the publish sites, which request their
    // own per-region sync, so nothing here owes the visibility walk.
    const bool wants_far_region = should_use_far_region_for_chunk(cx, cy, cz);
    const auto& members = region.active_chunk_keys;
    const bool in_active_mesh = region.active &&
                                std::find(members.begin(), members.end(), chunk_key) != members.end();
    if ((wants_far_region && !in_active_mesh) || (in_active_mesh && !wants_far_region)) {
        region.needs_immediate_rebuild = true;
    }
    region.region_size_xz = far_region_size_xz_;
}

void MeshManager::process_far_region_queue(int32_t max_rebuilds, double budget_ms) {
    if (max_rebuilds <= 0 || budget_ms <= 0.0 || !thread_pool || !chunk_map) {
        far_regions_partial_missing_cache_last = 0;
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    std::vector<std::pair<int32_t, uint64_t>> candidates;
    candidates.reserve(dirty_far_region_keys_.size());
    for (auto it = dirty_far_region_keys_.begin(); it != dirty_far_region_keys_.end();) {
        const uint64_t region_key = *it;
        const auto region_it = far_regions.find(region_key);
        // A cleared flag or a dropped region leaves the set on the next pass.
        if (region_it == far_regions.end() || !region_it->second.dirty) {
            it = dirty_far_region_keys_.erase(it);
            continue;
        }
        const FarRegionRenderData& region = region_it->second;
        if (region.pending_builds.load(std::memory_order_relaxed) > 0 ||
            region.pending_uploads > 0) {
            ++it;
            continue;
        }
        // Debounce: give a burst of cache arrivals time to settle before
        // rebuilding, so streaming a region does not schedule N rebuilds.
        const double elapsed_ms = std::chrono::duration<double, std::milli>(now - region.last_dirty_at).count();
        if (elapsed_ms < kFarRegionDebounceMs && !region.needs_immediate_rebuild) {
            ++it;
            continue;
        }
        int32_t rx, ry, rz;
        ChunkMap::decode_chunk_key(region_key, rx, ry, rz);
        const int32_t region_size = region.region_size_xz;
        const int32_t center_x = rx * region_size + region_size / 2;
        const int32_t center_z = rz * region_size + region_size / 2;
        candidates.emplace_back(player_chunk_dist_sq(center_x, ry, center_z), region_key);
        ++it;
    }

    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        return a.first < b.first;
    });

    int32_t scheduled = 0;
    const auto schedule_start = std::chrono::steady_clock::now();
    for (const auto& candidate : candidates) {
        const uint64_t region_key = candidate.second;
        if (scheduled >= max_rebuilds) {
            break;
        }
        const double scheduled_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - schedule_start).count();
        if (scheduled_ms >= budget_ms) {
            break;
        }

        auto it = far_regions.find(region_key);
        if (it == far_regions.end()) {
            continue;
        }
        FarRegionRenderData& region = it->second;
        if (!region.dirty || region.pending_builds.load(std::memory_order_relaxed) > 0 ||
            region.pending_uploads > 0) {
            continue;
        }

        int32_t rx, ry, rz;
        ChunkMap::decode_chunk_key(region_key, rx, ry, rz);
        const int32_t region_size = region.region_size_xz;
        const int32_t base_cx = rx * region_size;
        const int32_t base_cz = rz * region_size;

        struct BuildSource {
            int32_t local_chunk_x = 0;
            int32_t local_chunk_z = 0;
            uint64_t chunk_key = 0;
            std::shared_ptr<CachedFarChunkMesh> cache;
        };

        // The region's sources are maintained by the dirty marks: no chunk-map
        // scan, no resumable cursor. This is a map iteration over the caches
        // the region already owns, and the build starts immediately.
        std::vector<BuildSource> sources;
        std::vector<uint64_t> member_chunk_keys;
        sources.reserve(region.far_sources.size());
        member_chunk_keys.reserve(region.far_sources.size());
        for (const auto& [chunk_key, cache] : region.far_sources) {
            if (!cache) continue;
            int32_t scx, scy, scz;
            ChunkMap::decode_chunk_key(chunk_key, scx, scy, scz);
            if (!should_use_far_region_for_chunk(scx, scy, scz)) continue;
            sources.push_back({scx - base_cx, scz - base_cz, chunk_key, cache});
            member_chunk_keys.push_back(chunk_key);
        }

        if (sources.size() < 2) {
            ensure_far_region_instance(region, region_key, false);
            // Do not walk the members here: the incremental visibility pass
            // owns that walk now. Keeping the keys lets it show them.
            request_far_region_visibility_refresh();
            free_far_region_resources(region);
            region.dirty = false;
            region.needs_immediate_rebuild = false;
            continue;
        }

        region.dirty = false;
        region.needs_immediate_rebuild = false;
        const uint64_t revision = region.revision;
        region.pending_builds.fetch_add(1, std::memory_order_relaxed);

        const uint64_t build_epoch = async_epoch ? async_epoch->load(std::memory_order_acquire) : 0;
        const float spike_detail = far_lod_detail_level;
        const bool spike_smooth = smooth_lighting_enabled;
        thread_pool->fire_and_forget([this, sources = std::move(sources), member_chunk_keys = std::move(member_chunk_keys),
                                      region_key, revision, build_epoch, region_size = region.region_size_xz,
                                      spike_detail, spike_smooth]() mutable {
            int32_t rx_local, ry_local, rz_local;
            ChunkMap::decode_chunk_key(region_key, rx_local, ry_local, rz_local);
            const int32_t region_origin_x = rx_local * region_size * CHUNK_WIDTH;
            const int32_t region_origin_z = rz_local * region_size * CHUNK_DEPTH;

            region_snapshot_spike(member_chunk_keys, spike_detail, spike_smooth);

            CompletedRegionMesh completed;
            completed.region_key = region_key;
            completed.epoch = build_epoch;
            completed.revision = revision;
            completed.member_chunk_keys = std::move(member_chunk_keys);

            uint64_t region_hash = 1469598103934665603ull;
            for (const BuildSource& source : sources) {
                const int32_t offset_x = source.local_chunk_x * CHUNK_WIDTH;
                const int32_t offset_z = source.local_chunk_z * CHUNK_DEPTH;
                completed.mesh_data.append_stream(source.cache->mesh_data, offset_x, 0, offset_z);
                completed.water_mesh_data.append_stream(source.cache->water_mesh_data, offset_x, 0, offset_z);
                // Order-independent: the source map is unordered and the merged
                // geometry does not depend on the append order.
                uint64_t child = source.cache->content_hash;
                child ^= source.chunk_key + 0x9e3779b97f4a7c15ull + (child << 6) + (child >> 2);
                region_hash ^= child;
            }
            region_hash ^= static_cast<uint64_t>(sources.size()) * 0x9e3779b97f4a7c15ull;
            completed.content_hash = region_hash != 0 ? region_hash : 1;

            {
                std::lock_guard<std::mutex> lock(completed_far_region_meshes_mutex);
                completed_far_region_meshes.push(std::move(completed));
                completed_far_region_mesh_count.fetch_add(1, std::memory_order_relaxed);
            }
            (void)region_origin_x;
            (void)region_origin_z;
        }, PoolTaskClass::Far);
        ++scheduled;
    }

    far_regions_partial_missing_cache_last = 0;
}

} // namespace VoxelEngine
