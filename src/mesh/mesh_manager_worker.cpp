#include "mesh/mesh_manager_internal.hpp"

#include "core/hash_utils.hpp"
#include "mesh/mesh_content_hash.hpp"
#include "mesh/mesh_streams.hpp"
#include <godot_cpp/variant/vector3.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <cstring>
#include <optional>

namespace VoxelEngine {

using namespace godot;

// The CPU half of a build is bytes now (mesh/mesh_streams.hpp, engine-free); this
// function is the adapter that hands those bytes to the engine's arrays. It is
// the half the render handle swap (M2) replaces, and it is kept to a resize and
// four copies so there is nothing here to double-check against the stream.
PackedBuiltMeshData pack_vertex_array(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices) {
    PackedBuiltMeshData packed;
    if (vertices.empty() || indices.empty()) {
        packed.empty = true;
        return packed;
    }
    const ChunkSurfaceStreams streams = pack_chunk_streams(vertices, indices);
    packed.empty = false;
    const size_t n = streams.vertex_count();
    packed.vertices.resize(n);
    packed.custom0.resize(n * 4);
    packed.custom1.resize(n * 4);
    packed.custom2.resize(n * 4);
    packed.indices.resize(streams.index_count());

    // Element by element rather than a memcpy of 12 bytes per vertex, because
    // PackedVector3Array stores real_t and a double-precision build would not be
    // the float array the stream holds.
    Vector3* v_ptr = packed.vertices.ptrw();
    const uint8_t* positions = streams.position_bytes();
    for (size_t i = 0; i < n; i++) {
        float xyz[3];
        std::memcpy(xyz, positions + i * render::kChunkStreamStrides[0], sizeof(xyz));
        v_ptr[i] = Vector3(xyz[0], xyz[1], xyz[2]);
    }
    std::memcpy(packed.custom0.ptrw(), streams.light_bytes(), n * 4);
    std::memcpy(packed.custom1.ptrw(), streams.material_bytes(), n * 4);
    std::memcpy(packed.custom2.ptrw(), streams.uv_bytes(), n * 4);
    std::memcpy(packed.indices.ptrw(), streams.index_data(),
                static_cast<size_t>(streams.index_count()) * sizeof(int32_t));
    return packed;
}

void append_packed_mesh_data(PackedBuiltMeshData& dst, const PackedBuiltMeshData& src,
                             int32_t offset_x, int32_t offset_y, int32_t offset_z) {
    if (src.empty) {
        return;
    }

    const int32_t dst_vertex_offset = dst.vertices.size();
    const int32_t src_vertex_count = src.vertices.size();
    const int32_t src_index_count = src.indices.size();
    const int32_t old_index_count = dst.indices.size();

    dst.vertices.resize(dst_vertex_offset + src_vertex_count);
    dst.custom0.resize(static_cast<size_t>(dst_vertex_offset + src_vertex_count) * 4);
    dst.custom1.resize(static_cast<size_t>(dst_vertex_offset + src_vertex_count) * 4);
    dst.custom2.resize(static_cast<size_t>(dst_vertex_offset + src_vertex_count) * 4);
    dst.indices.resize(old_index_count + src_index_count);

    const Vector3* src_vertices = src.vertices.ptr();
    Vector3* dst_vertices = dst.vertices.ptrw();
    for (int32_t i = 0; i < src_vertex_count; ++i) {
        const Vector3& v = src_vertices[i];
        dst_vertices[dst_vertex_offset + i] = Vector3(
            v.x + static_cast<float>(offset_x),
            v.y + static_cast<float>(offset_y),
            v.z + static_cast<float>(offset_z));
    }

    if (src_vertex_count > 0) {
        std::memcpy(dst.custom0.ptrw() + static_cast<size_t>(dst_vertex_offset) * 4, src.custom0.ptr(), static_cast<size_t>(src_vertex_count) * 4);
        std::memcpy(dst.custom1.ptrw() + static_cast<size_t>(dst_vertex_offset) * 4, src.custom1.ptr(), static_cast<size_t>(src_vertex_count) * 4);
        std::memcpy(dst.custom2.ptrw() + static_cast<size_t>(dst_vertex_offset) * 4, src.custom2.ptr(), static_cast<size_t>(src_vertex_count) * 4);
    }

    const int32_t* src_indices = src.indices.ptr();
    int32_t* dst_indices = dst.indices.ptrw();
    for (int32_t i = 0; i < src_index_count; ++i) {
        dst_indices[old_index_count + i] = src_indices[i] + dst_vertex_offset;
    }

    dst.empty = false;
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

        PackedBuiltMeshData packed_mesh = pack_vertex_array(builder.get_vertices(), builder.get_indices());
        PackedBuiltMeshData water_mesh = pack_vertex_array(builder.get_water_vertices(), builder.get_water_indices());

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
