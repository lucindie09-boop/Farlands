#include "mesh/mesh_manager_internal.hpp"

#include <tuple>
#include <vector>

namespace VoxelEngine {

// The queue-facing entry points of the rebuild path, split out of
// mesh_manager_rebuild.cpp (the 500-line cap): the full dirty scan, the deferred
// lookup requeue and the in-flight waiter drain. The per-chunk pop
// (rebuild_rendering_server_mesh / rebuild_chunk_mesh) stays in
// mesh_manager_rebuild.cpp.

void MeshManager::rebuild_all_meshes_with_neighbors(uint64_t epoch) {
    if (!chunk_map) return;
    std::vector<std::tuple<int32_t, int32_t, int32_t>> dirty_chunks;
    chunk_map->for_each([&](uint64_t key, const std::unique_ptr<ChunkRenderData>& render_data) {
        if (render_data->is_mesh_dirty) {
            int32_t chunk_x, chunk_y, chunk_z;
            ChunkMap::decode_chunk_key(key, chunk_x, chunk_y, chunk_z);
            dirty_chunks.emplace_back(chunk_x, chunk_y, chunk_z);
        }
    });
    // By reference: the three coordinates are read, never written, and the tuple
    // they are bound from lives in the vector for the whole walk.
    for (const auto& [chunk_x, chunk_y, chunk_z] : dirty_chunks) {
        ChunkRenderData* render_data = chunk_map->get_chunk_render_data(chunk_x, chunk_y, chunk_z);
        ChunkRenderData* d_x_neg = chunk_map->get_chunk_render_data(chunk_x - 1, chunk_y, chunk_z);
        ChunkRenderData* d_x_pos = chunk_map->get_chunk_render_data(chunk_x + 1, chunk_y, chunk_z);
        ChunkRenderData* d_y_neg = chunk_map->get_chunk_render_data(chunk_x, chunk_y - 1, chunk_z);
        ChunkRenderData* d_y_pos = chunk_map->get_chunk_render_data(chunk_x, chunk_y + 1, chunk_z);
        ChunkRenderData* d_z_neg = chunk_map->get_chunk_render_data(chunk_x, chunk_y, chunk_z - 1);
        ChunkRenderData* d_z_pos = chunk_map->get_chunk_render_data(chunk_x, chunk_y, chunk_z + 1);
        if (render_data) {
            rebuild_rendering_server_mesh(chunk_x, chunk_y, chunk_z, epoch, render_data,
                                          d_x_neg, d_x_pos, d_y_neg, d_y_pos, d_z_neg, d_z_pos);
        }
    }
}

void MeshManager::requeue_deferred_lookups() {
    if (deferred_lookup_chunks_.empty()) return;
    for (uint64_t key : deferred_lookup_chunks_) {
        int32_t cx, cy, cz;
        ChunkMap::decode_chunk_key(key, cx, cy, cz);
        // Straight into the queue, not queue_dirty_chunk: the chunk is already
        // dirty (that is why it was being rebuilt), and the wrapper's render-data
        // lookup would spend the shared acquisition this defer just avoided,
        // plus a far-region dirty mark for a cache that did not change.
        mesh_queue.queue_dirty_chunk(key, player_chunk_dist_sq(cx, cy, cz), false);
    }
    deferred_lookup_chunks_.clear();
}

void MeshManager::rescan_distance_deferred_chunks() {
    if (distance_deferred_chunks_.empty() || !chunk_map || mesh_render_distance <= 0 ||
        last_player_chunk_x == INT32_MIN) {
        return;
    }
    const int64_t rd_sq = static_cast<int64_t>(mesh_render_distance) * mesh_render_distance;
    for (auto it = distance_deferred_chunks_.begin(); it != distance_deferred_chunks_.end();) {
        int32_t cx, cy, cz;
        ChunkMap::decode_chunk_key(*it, cx, cy, cz);
        ChunkRenderData* render_data = chunk_map->get_chunk_render_data(cx, cy, cz);
        // Unloaded, or already rebuilt through another dirty path.
        if (render_data == nullptr || !render_data->is_mesh_dirty) {
            it = distance_deferred_chunks_.erase(it);
            continue;
        }
        const int64_t dx = static_cast<int64_t>(cx) - last_player_chunk_x;
        const int64_t dz = static_cast<int64_t>(cz) - last_player_chunk_z;
        if (dx * dx + dz * dz <= rd_sq) {
            queue_dirty_chunk(cx, cy, cz);
            it = distance_deferred_chunks_.erase(it);
        } else {
            ++it;
        }
    }
}

void MeshManager::drain_in_flight_waiters() {
    if (in_flight_waiters_.empty() || !chunk_map) {
        return;
    }
    for (auto it = in_flight_waiters_.begin(); it != in_flight_waiters_.end();) {
        int32_t cx = 0, cy = 0, cz = 0;
        ChunkMap::decode_chunk_key(*it, cx, cy, cz);
        ChunkRenderData* render_data = chunk_map->get_chunk_render_data(cx, cy, cz);
        // Gone (unloaded) or still building: keep waiting.
        // pending_mesh_builds decrements on both completion and epoch discard,
        // so a live key always resolves; a dead one is dropped here.
        if (render_data == nullptr) {
            it = in_flight_waiters_.erase(it);
            continue;
        }
        if (render_data->pending_mesh_builds.load(std::memory_order_acquire) > 0) {
            ++it;
            continue;
        }
        queue_immediate_dirty_chunk(cx, cy, cz);
        it = in_flight_waiters_.erase(it);
    }
}

} // namespace VoxelEngine
