#include "mesh/mesh_manager_internal.hpp"

#include "core/hash_utils.hpp"
#include "mesh/mesh_content_hash.hpp"
#include "mesh/mesh_streams.hpp"
#include <optional>

namespace VoxelEngine {

// The CPU half of a build is bytes (mesh/mesh_streams.hpp, engine-free), and since
// the render handle swap that is the only form a built mesh takes: the device is
// handed these streams directly, and nothing copies them into engine arrays on
// the build path any more.
ChunkSurfaceStreams pack_vertex_array(const std::vector<Vertex>& vertices,
                                      const std::vector<uint32_t>& indices) {
    return pack_chunk_streams(vertices, indices);
}


void MeshBuildTask::execute() {
        // The whole task: the 3x3x3 shared band, 26 neighbour lookups, the build,
        // two vertex packs and the content hash. `build_mesh` is only the middle of
        // that, and the tail's 0.7 ms a build is measured against this timer to see
        // how much of the task is the mesher and how much is everything around it.
        ScopedTimer task_timer(MeshBuilder::get_perf_timer(), TimerID::MeshWorkerTask);
        thread_local MeshBuilder builder;
        builder.set_smooth_lighting(smooth_lighting);
        builder.set_detail_level(detail_level);
        builder.set_greedy_enabled(greedy_enabled);
        builder.set_quad_recording(record_quads);

        // Narrow work to only dirty sub-chunks
        MeshBuilder::SubChunkBounds bounds;
        bool have_bounds = false;
        if (partial && have_dirty_bounds) {
            // Block-level bbox: a single-block edit remeshes only a ~3³ region.
            bounds = dirty_bounds;
            have_bounds = true;
        } else if (dirty_subchunks != 0xFF) {
            int32_t x_min = CHUNK_WIDTH, x_max = 0;
            int32_t y_min = CHUNK_HEIGHT, y_max = 0;
            int32_t z_min = CHUNK_DEPTH, z_max = 0;
            for (int32_t sx = 0; sx < SUBCHUNK_DIM; ++sx) {
                for (int32_t sy = 0; sy < SUBCHUNK_DIM; ++sy) {
                    for (int32_t sz = 0; sz < SUBCHUNK_DIM; ++sz) {
                        const int32_t idx = sx + sy * SUBCHUNK_DIM + sz * SUBCHUNK_DIM * SUBCHUNK_DIM;
                        if (dirty_subchunks & (1 << idx)) {
                            if (sx * SUBCHUNK_SIZE < x_min) x_min = sx * SUBCHUNK_SIZE;
                            if ((sx + 1) * SUBCHUNK_SIZE > x_max) x_max = (sx + 1) * SUBCHUNK_SIZE;
                            if (sy * SUBCHUNK_SIZE < y_min) y_min = sy * SUBCHUNK_SIZE;
                            if ((sy + 1) * SUBCHUNK_SIZE > y_max) y_max = (sy + 1) * SUBCHUNK_SIZE;
                            if (sz * SUBCHUNK_SIZE < z_min) z_min = sz * SUBCHUNK_SIZE;
                            if ((sz + 1) * SUBCHUNK_SIZE > z_max) z_max = (sz + 1) * SUBCHUNK_SIZE;
                        }
                    }
                }
            }
            if (x_min < x_max && y_min < y_max && z_min < z_max) {
                bounds.x_min = x_min; bounds.x_max = x_max;
                bounds.y_min = y_min; bounds.y_max = y_max;
                bounds.z_min = z_min; bounds.z_max = z_max;
                have_bounds = true;
            }
        } else {
            bounds = {0, CHUNK_WIDTH, 0, CHUNK_HEIGHT, 0, CHUNK_DEPTH};
        }
        builder.set_subchunk_bounds(bounds);

        ChunkRenderData* all_neighbors[26] = {};
        static constexpr int32_t kNeighborOffsets[26][3] = {
            {-1,0,0},{1,0,0},{0,-1,0},{0,1,0},{0,0,-1},{0,0,1},
            {-1,0,-1},{-1,0,1},{1,0,-1},{1,0,1},
            {-1,-1,0},{1,-1,0},{-1,1,0},{1,1,0},
            {0,-1,-1},{0,-1,1},{0,1,-1},{0,1,1},
            {-1,-1,-1},{1,-1,-1},{-1,1,-1},{1,1,-1},
            {-1,-1,1},{1,-1,1},{-1,1,1},{1,1,1}
        };
        // Acquire a shared lock over the center chunk and its 26 neighbors for
        // the whole data read. Writers (block edits, light region recomputes,
        // player light) hold exclusive locks on the same 3x3x3 neighborhood, so
        // this serializes the build against any concurrent mutation of block or
        // light data. The previous pin-only scheme only protected against chunk
        // erasure and raced with those writers: on restart, chunks containing
        // light-source blocks triggered a recompute worker that mutated a
        // neighbor's section palettes while this build read them.
        std::optional<ChunkMap::ShardLock> build_lock;
        {
            // The band half of the task: the 27-key shared acquisition and the
            // neighbour probes under it. `MeshWorkerTask` minus `BuildMesh` minus
            // `MeshWorkerTail` is the mesher's own frame around them, and this is
            // the part a "copy then release" fix would have to shrink.
            ScopedTimer band_timer(MeshBuilder::get_perf_timer(), TimerID::MeshWorkerBand);
            if (chunk_map) {
                uint64_t build_keys[27] = {};
                build_keys[0] = chunk_map->get_chunk_key(chunk_x, chunk_y, chunk_z);
                for (int i = 0; i < 26; i++) {
                    build_keys[i + 1] = chunk_map->get_chunk_key(
                        chunk_x + kNeighborOffsets[i][0],
                        chunk_y + kNeighborOffsets[i][1],
                        chunk_z + kNeighborOffsets[i][2]);
                }
                build_lock.emplace(chunk_map->lock_keys(build_keys));
                for (int i = 0; i < 26; i++) {
                    all_neighbors[i] = chunk_map->get_chunk_render_data_fast(
                        chunk_x + kNeighborOffsets[i][0],
                        chunk_y + kNeighborOffsets[i][1],
                        chunk_z + kNeighborOffsets[i][2]);
                }
            }
        }
        auto data_or_null = [](ChunkRenderData* rd) -> const ChunkData* {
            return (rd && rd->data) ? rd->data.get() : nullptr;
        };

        if (partial && have_bounds && !prev_quads.empty()) {
            MeshBuilder::NeighborPtrs neighbors;
            neighbors.neg_x = data_or_null(all_neighbors[0]);
            neighbors.pos_x = data_or_null(all_neighbors[1]);
            neighbors.neg_y = data_or_null(all_neighbors[2]);
            neighbors.pos_y = data_or_null(all_neighbors[3]);
            neighbors.neg_z = data_or_null(all_neighbors[4]);
            neighbors.pos_z = data_or_null(all_neighbors[5]);
            neighbors.neg_x_neg_z = data_or_null(all_neighbors[6]);
            neighbors.neg_x_pos_z = data_or_null(all_neighbors[7]);
            neighbors.pos_x_neg_z = data_or_null(all_neighbors[8]);
            neighbors.pos_x_pos_z = data_or_null(all_neighbors[9]);
            neighbors.neg_x_neg_y = data_or_null(all_neighbors[10]);
            neighbors.pos_x_neg_y = data_or_null(all_neighbors[11]);
            neighbors.neg_x_pos_y = data_or_null(all_neighbors[12]);
            neighbors.pos_x_pos_y = data_or_null(all_neighbors[13]);
            neighbors.neg_y_neg_z = data_or_null(all_neighbors[14]);
            neighbors.neg_y_pos_z = data_or_null(all_neighbors[15]);
            neighbors.pos_y_neg_z = data_or_null(all_neighbors[16]);
            neighbors.pos_y_pos_z = data_or_null(all_neighbors[17]);
            neighbors.neg_x_neg_y_neg_z = data_or_null(all_neighbors[18]);
            neighbors.pos_x_neg_y_neg_z = data_or_null(all_neighbors[19]);
            neighbors.neg_x_pos_y_neg_z = data_or_null(all_neighbors[20]);
            neighbors.pos_x_pos_y_neg_z = data_or_null(all_neighbors[21]);
            neighbors.neg_x_neg_y_pos_z = data_or_null(all_neighbors[22]);
            neighbors.pos_x_neg_y_pos_z = data_or_null(all_neighbors[23]);
            neighbors.neg_x_pos_y_pos_z = data_or_null(all_neighbors[24]);
            neighbors.pos_x_pos_y_pos_z = data_or_null(all_neighbors[25]);
            builder.build_mesh_incremental(
                *render_data->data, prev_quads, prev_light_checksums, bounds, neighbors);
        } else {
            builder.build_mesh(
                *render_data->data,
                data_or_null(all_neighbors[0]),  // neg_x
                data_or_null(all_neighbors[1]),  // pos_x
                data_or_null(all_neighbors[2]),  // neg_y
                data_or_null(all_neighbors[3]),  // pos_y
                data_or_null(all_neighbors[4]),  // neg_z
                data_or_null(all_neighbors[5]),  // pos_z
                data_or_null(all_neighbors[6]),  // neg_x_neg_z
                data_or_null(all_neighbors[7]),  // neg_x_pos_z
                data_or_null(all_neighbors[8]),  // pos_x_neg_z
                data_or_null(all_neighbors[9]),  // pos_x_pos_z
                data_or_null(all_neighbors[10]), // neg_x_neg_y
                data_or_null(all_neighbors[11]), // pos_x_neg_y
                data_or_null(all_neighbors[12]), // neg_x_pos_y
                data_or_null(all_neighbors[13]), // pos_x_pos_y
                data_or_null(all_neighbors[14]), // neg_y_neg_z
                data_or_null(all_neighbors[15]), // neg_y_pos_z
                data_or_null(all_neighbors[16]), // pos_y_neg_z
                data_or_null(all_neighbors[17]), // pos_y_pos_z
                data_or_null(all_neighbors[18]), // neg_x_neg_y_neg_z
                data_or_null(all_neighbors[19]), // pos_x_neg_y_neg_z
                data_or_null(all_neighbors[20]), // neg_x_pos_y_neg_z
                data_or_null(all_neighbors[21]), // pos_x_pos_y_neg_z
                data_or_null(all_neighbors[22]), // neg_x_neg_y_pos_z
                data_or_null(all_neighbors[23]), // pos_x_neg_y_pos_z
                data_or_null(all_neighbors[24]), // neg_x_pos_y_pos_z
                data_or_null(all_neighbors[25])  // pos_x_pos_y_pos_z
            );
        }

        // The tail half of the task, still inside the shared band: the vertex
        // packs, the content hash, the queue push and the pending-count release.
        // If this is a large share of MeshWorkerTask, releasing the band before
        // it (the data the build needs is already copied into `builder`) is the
        // cheap half of the 23 ms convoy fix; if BuildMesh dominates, the hold
        // is the mesher and only a narrower band helps.
        ScopedTimer tail_timer(MeshBuilder::get_perf_timer(), TimerID::MeshWorkerTail);
        ChunkSurfaceStreams packed_mesh = pack_vertex_array(builder.get_vertices(), builder.get_indices());
        ChunkSurfaceStreams water_mesh = pack_vertex_array(builder.get_water_vertices(), builder.get_water_indices());

        // Content hash for upload deduplication. Both surfaces go into it: the
        // upload adds them together, so hashing the opaque mesh alone skipped the
        // whole upload whenever only the water changed — which is what flowing
        // water does, being transparent. See mesh/mesh_content_hash.hpp.
        const uint64_t content_hash = mesh_content_hash(
            builder.get_vertices(), builder.get_indices(),
            builder.get_water_vertices(), builder.get_water_indices());

        if (async_epoch && epoch != async_epoch->load(std::memory_order_acquire)) {
            render_data->pending_mesh_builds.fetch_sub(1, std::memory_order_relaxed);
            render_data->pending_mesh_uploads.fetch_sub(1, std::memory_order_relaxed);
            return;
        }

        CompletedMesh completed;
        completed.chunk_x = chunk_x;
        completed.chunk_y = chunk_y;
        completed.chunk_z = chunk_z;
        completed.epoch = epoch;
        completed.mesh_job_serial = mesh_job_serial;
        completed.source_chunk = render_data;
        completed.mesh_data = std::move(packed_mesh);
        completed.water_mesh_data = std::move(water_mesh);
        completed.mesh_content_hash = content_hash;
        completed.detail_level = detail_level;
        completed.quads = builder.get_quads();
        completed.light_checksums = builder.get_light_checksums();
        completed.greedy_mode = greedy_enabled;
        completed.dirty_subchunks = dirty_subchunks;

        chunk_scheduler->push_completed_mesh(std::move(completed), high_priority);

        render_data->pending_mesh_builds.fetch_sub(1, std::memory_order_relaxed);
}

} // namespace VoxelEngine
