// The far-region member visibility walk, split from mesh_manager_far.cpp when
// the per-region sync work pushed that file over the size cap. See
// mesh_manager_far.cpp for the region lifecycle these functions serve.

#include "mesh/mesh_manager_internal.hpp"

#include <algorithm>

namespace VoxelEngine {

void MeshManager::sync_far_region_member(FarRegionRenderData& region, uint64_t chunk_key) {
    if (!chunk_map) return;
    int32_t cx, cy, cz;
    ChunkMap::decode_chunk_key(chunk_key, cx, cy, cz);
    ChunkRenderData* render_data = chunk_map->get_chunk_render_data(cx, cy, cz);
    if (!render_data || !render_data->instance().is_valid()) {
        return;
    }
    // What the region DRAWS decides, not what the chunk would like to be. A
    // chunk that has just promoted to full detail is still listed in the
    // region's active mesh until that mesh is rebuilt and uploaded; asking
    // should_use_far_region_for_chunk (which is already false for a full-detail
    // chunk) showed its own instance at the same time and the two water
    // surfaces overlapped and z-fought. If the region lists the chunk, the
    // region draws it and the chunk's own instance stays hidden; when a later
    // region build drops the chunk, the upload reports it through
    // visibility_extra_keys and this same function is called again with it no
    // longer a member, so the full-detail instance appears.
    const bool in_region_mesh =
        region.active &&
        std::find(region.active_chunk_keys.begin(), region.active_chunk_keys.end(), chunk_key) !=
            region.active_chunk_keys.end();
    const bool show_chunk = is_chunk_within_render_distance(cx, cy, cz) && !in_region_mesh;
    if (show_chunk) {
        show_chunk_instance(render_data, cx, cy, cz);
    } else {
        hide_chunk_instance(render_data);
    }
}

void MeshManager::sync_visibility_extra_member(uint64_t chunk_key) {
    if (!chunk_map) return;
    int32_t cx, cy, cz;
    ChunkMap::decode_chunk_key(chunk_key, cx, cy, cz);
    ChunkRenderData* render_data = chunk_map->get_chunk_render_data(cx, cy, cz);
    if (!render_data || !render_data->instance().is_valid()) return;
    if (is_chunk_within_render_distance(cx, cy, cz)) {
        show_chunk_instance(render_data, cx, cy, cz);
    } else {
        hide_chunk_instance(render_data);
    }
}

void MeshManager::sync_far_region_members_visibility(FarRegionRenderData& region) {
    region.member_sync_cursor = 0;
    region.member_sync_pending = false;
    if (!chunk_map) return;
    for (uint64_t chunk_key : region.active_chunk_keys) {
        sync_far_region_member(region, chunk_key);
    }
    region.member_sync_pending = false;
    region.member_sync_cursor = 0;
}

namespace {

// Per-axis [min,max] distance from point p to interval [lo,hi].
inline void axis_span(int32_t lo, int32_t hi, int32_t p, int32_t& dmin, int32_t& dmax) {
    if (p < lo) {
        dmin = lo - p;
        dmax = hi - p;
    } else if (p > hi) {
        dmin = p - hi;
        dmax = p - lo;
    } else {
        dmin = 0;
        dmax = std::max(p - lo, hi - p);
    }
}

} // namespace

void MeshManager::request_far_region_visibility_refresh() {
    if (far_visibility_pending_) return;
    far_visibility_keys_.clear();
    far_visibility_keys_.reserve(far_regions.size());
    for (const auto& entry : far_regions) {
        far_visibility_keys_.push_back(entry.first);
    }
    far_visibility_cursor_ = 0;
    // Per-region requests are NOT cleared: the full walk may skip a region the
    // straddle test clears, and a publish's member sync is exactly the work a
    // skip would drop. Hot entries drain first either way.
    far_visibility_pending_ = !far_visibility_keys_.empty();
}

bool MeshManager::far_region_visibility_may_have_flipped(
    const FarRegionRenderData& region, uint64_t region_key) const {
    if (!region.visibility_synced || last_player_chunk_x == INT32_MIN ||
        region.sync_player_x == INT32_MIN) {
        return true;
    }
    if (mesh_render_distance != region.sync_render_distance ||
        lod_distance != region.sync_lod_distance ||
        far_lod_distance != region.sync_far_lod_distance) {
        return true;
    }
    // Region lifecycle is a sync input too: a region that was freed (or
    // republished) since its members were last walked owes them a re-sync even
    // when no distance shell moved -- in_region_mesh reads `active` directly.
    if (region.sync_active != region.active) {
        return true;
    }
    int32_t rx, ry, rz;
    ChunkMap::decode_chunk_key(region_key, rx, ry, rz);
    // Members share the region's cy and span its xz cell, so the whole cell is
    // the conservative box: a straddle anywhere in it forces the walk.
    const int32_t x0 = rx * far_region_size_xz_;
    const int32_t x1 = x0 + far_region_size_xz_ - 1;
    const int32_t z0 = rz * far_region_size_xz_;
    const int32_t z1 = z0 + far_region_size_xz_ - 1;
    const int32_t px[2] = {region.sync_player_x, last_player_chunk_x};
    const int32_t py[2] = {region.sync_player_y, last_player_chunk_y};
    const int32_t pz[2] = {region.sync_player_z, last_player_chunk_z};
    for (int end = 0; end < 2; ++end) {
        int32_t dxmin, dxmax, dymin, dymax, dzmin, dzmax;
        axis_span(x0, x1, px[end], dxmin, dxmax);
        axis_span(ry, ry, py[end], dymin, dymax);
        axis_span(z0, z1, pz[end], dzmin, dzmax);
        if (mesh_render_distance > 0) {
            const int64_t rd2 =
                static_cast<int64_t>(mesh_render_distance) * mesh_render_distance;
            const int64_t emin = static_cast<int64_t>(dxmin) * dxmin +
                                 static_cast<int64_t>(dzmin) * dzmin;
            const int64_t emax = static_cast<int64_t>(dxmax) * dxmax +
                                 static_cast<int64_t>(dzmax) * dzmax;
            if (emin <= rd2 && emax > rd2) {
                return true;
            }
        }
        const int32_t cheb_min = std::max({dxmin, dymin, dzmin});
        const int32_t cheb_max = std::max({dxmax, dymax, dzmax});
        // The shells eligibility can flip on: the two reduced-detail starts
        // (a member is far-region eligible once its detail drops under 1.0) and
        // the lod0-merge handoff. Extra shells only cost walks, never wrong
        // skips, so all three are tested unconditionally.
        const int32_t shells[] = {lod_distance + 2, far_lod_distance + 2,
                                  lod0_region_min_distance_ + 1};
        for (const int32_t shell : shells) {
            if (cheb_min < shell && cheb_max >= shell) {
                return true;
            }
        }
    }
    return false;
}

void MeshManager::request_far_region_visibility_for(uint64_t region_key) {
    far_visibility_hot_.insert(region_key);
}

bool MeshManager::process_far_region_visibility_one(uint64_t region_key,
                                                     std::chrono::steady_clock::time_point start,
                                                     double budget_ms) {
    auto it = far_regions.find(region_key);
    if (it == far_regions.end()) {
        return true;
    }
    FarRegionRenderData& region = it->second;
    bool any_visible_members = false;
    for (uint64_t chunk_key : region.active_chunk_keys) {
        int32_t cx, cy, cz;
        ChunkMap::decode_chunk_key(chunk_key, cx, cy, cz);
        if (should_use_far_region_for_chunk(cx, cy, cz)) {
            any_visible_members = true;
            break;
        }
    }
    ensure_far_region_instance(region, region_key, any_visible_members);
    if (!region.member_sync_pending) {
        region.member_sync_cursor = 0;
        region.member_sync_pending = true;
        // A fresh member walk records the inputs it syncs under. A walk the
        // budget splits across frames keeps the first attempt's inputs, so
        // the skip test stays conservative however far the player drifted
        // while the cursors crept forward.
        region.visibility_synced = true;
        region.sync_active = region.active;
        region.sync_player_x = last_player_chunk_x;
        region.sync_player_y = last_player_chunk_y;
        region.sync_player_z = last_player_chunk_z;
        region.sync_render_distance = mesh_render_distance;
        region.sync_lod_distance = lod_distance;
        region.sync_far_lod_distance = far_lod_distance;
    }
    const double member_start_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    while (region.member_sync_cursor < region.active_chunk_keys.size()) {
        sync_far_region_member(region, region.active_chunk_keys[region.member_sync_cursor]);
        ++region.member_sync_cursor;
        const double member_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        if (member_ms - member_start_ms >= budget_ms) break;
    }
    if (region.member_sync_cursor < region.active_chunk_keys.size()) {
        return false;
    }
    region.member_sync_pending = false;
    region.member_sync_cursor = 0;
    const double extra_start_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    while (region.visibility_extra_cursor < region.visibility_extra_keys.size()) {
        sync_visibility_extra_member(
            region.visibility_extra_keys[region.visibility_extra_cursor]);
        ++region.visibility_extra_cursor;
        const double extra_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        if (extra_ms - extra_start_ms >= budget_ms) break;
    }
    if (region.visibility_extra_cursor < region.visibility_extra_keys.size()) {
        return false;
    }
    region.visibility_extra_keys.clear();
    region.visibility_extra_cursor = 0;
    return true;
}

void MeshManager::process_far_region_visibility(double budget_ms) {
    if ((!far_visibility_pending_ && far_visibility_hot_.empty()) || budget_ms <= 0.0) return;
    const auto start = std::chrono::steady_clock::now();
    // Per-region requests first: a publish or dirty mark names its region, so
    // only that region re-syncs its members. The full walk below stays for the
    // player-chunk crossing, where every region's eligibility can flip at once.
    if (!far_visibility_hot_.empty()) {
        const std::vector<uint64_t> hot(far_visibility_hot_.begin(), far_visibility_hot_.end());
        far_visibility_hot_.clear();
        for (size_t i = 0; i < hot.size(); ++i) {
            const double elapsed_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count();
            if (elapsed_ms >= budget_ms ||
                !process_far_region_visibility_one(hot[i], start, budget_ms)) {
                far_visibility_hot_.insert(hot.begin() + static_cast<std::ptrdiff_t>(i), hot.end());
                return;
            }
        }
    }
    while (far_visibility_cursor_ < far_visibility_keys_.size()) {
        const uint64_t region_key = far_visibility_keys_[far_visibility_cursor_++];
        const auto rit = far_regions.find(region_key);
        const bool resync_pending =
            rit != far_regions.end() &&
            (rit->second.member_sync_pending ||
             rit->second.visibility_extra_cursor < rit->second.visibility_extra_keys.size());
        if (!resync_pending && rit != far_regions.end() &&
            !far_region_visibility_may_have_flipped(rit->second, region_key)) {
            // No member's eligibility can have moved since the walk's origin,
            // so the region check and every member sync would recompute the
            // answers the last sync already wrote.
        } else if (!process_far_region_visibility_one(region_key, start, budget_ms)) {
            // Same region next frame; do not advance past it.
            --far_visibility_cursor_;
            return;
        }
        const double elapsed_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        if (elapsed_ms >= budget_ms) break;
    }
    if (far_visibility_cursor_ >= far_visibility_keys_.size()) {
        far_visibility_pending_ = false;
        far_visibility_keys_.clear();
        far_visibility_cursor_ = 0;
    }
}

} // namespace VoxelEngine
