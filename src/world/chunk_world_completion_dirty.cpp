// Dirty-mesh half of the completion drain: chunks whose light pass finished
// (or that were marked directly) get queued for remesh here, split out of
// chunk_world.cpp to stay under the caps.
#include "world/chunk_world.hpp"

#include "world/chunk_world_completion_internal.hpp"
#include "mesh/mesh_manager.hpp"
#include "mesh/chunk_boundary_dirty.hpp"

#include <cstdint>

namespace VoxelEngine {

bool ChunkWorld::stage_pending_dirty(CompletionDrainState& drain) {
    if (drain.dirties_this_frame >= drain.dynamic_max_dirty || pending_chunk_dirty_mesh.empty()) {
        return false;
    }
    auto& dirties_this_frame = drain.dirties_this_frame;
    const uint64_t epoch = drain.epoch;

    PendingChunkStage stage = pending_chunk_dirty_mesh.front();
    pending_chunk_dirty_mesh.pop_front();
    dirties_this_frame++;
    bool dirty_stage_empty = true;
    ScopedStageLap dirty_stage_lap(install_profile_, InstallProfile::StageDirty, dirty_stage_empty);

    if (stage.epoch != epoch) {
        return true;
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
        if (!chunk_map.contains_fast(key)) return true;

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
    return true;
}

} // namespace VoxelEngine
