// Install half of the completion drain: one finished chunk per call moves from
// the scheduler's completed queue into the chunk map, with its pending
// placements, light-band flags, neighbour remesh fan-out and urgent mark.
// Split out of chunk_world.cpp to stay under the caps.
#include "world/chunk_world.hpp"

#include "world/chunk_world_completion_internal.hpp"
#include "mesh/mesh_manager.hpp"
#include "mesh/chunk_boundary_dirty.hpp"
#include "lighting/light_propagator.hpp"

#include <cstdint>
#include <memory>
#include <utility>

namespace VoxelEngine {

bool ChunkWorld::stage_pending_install(CompletionDrainState& drain) {
    if (drain.installs_this_frame >= drain.dynamic_max_installs) {
        return false;
    }
    auto& installs_this_frame = drain.installs_this_frame;
    auto& installed_count = drain.installed_count;
    const uint64_t epoch = drain.epoch;
    const int32_t player_cx = drain.player_cx;
    const int32_t player_cy = drain.player_cy;
    const int32_t player_cz = drain.player_cz;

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
        return false;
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
        return true;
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
    // NOTE: the mesh and drawable handles are created lazily in MeshManager
    // when a chunk actually needs a visible mesh. This avoids creating
    // tens of thousands of render resources for invisible chunks.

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
// A chunk arriving after the one below it already scanned leaves that chunk's
// columns seeded from open sky; if this chunk's bottom row is dark, the columns
// under it are queued for a downward rescan.
light_propagator->note_chunk_installed(completed.chunk_x, completed.chunk_y, completed.chunk_z);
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
    return true;
}

} // namespace VoxelEngine
