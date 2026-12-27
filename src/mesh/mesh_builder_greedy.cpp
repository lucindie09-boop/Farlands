#include "mesh/mesh_builder_greedy_internal.hpp"
#include "core/light_packing.hpp"
#include <cstddef>
#include <cstring>

namespace VoxelEngine {

// -------------------------------------------------------------------------
// Passive greedy meshing -- horizontal (top/bottom) runs
// -------------------------------------------------------------------------
void MeshBuilder::flush_horizontal_merge(const ChunkData& chunk, const ChunkNeighborAccessor& neighbors,
                                          int32_t z_start, int32_t z_end,
                                          int32_t y, int32_t x, FaceDirection direction,
                                          BlockID block_id, uint16_t light_key, int rotation,
                                          const float face_ao[4], const BlockRegistry& registry) {
    if (z_start < 0 || z_end <= z_start) return;

    // Partial rebuilds: only flush runs that intersect the dirty region.
    if (partial_mode_ && !(z_start < partial_bounds_.z_max && z_end > partial_bounds_.z_min)) return;

    if (z_end - z_start > 1) {
        bool has_occlusion = (face_ao[0] < 1.0f || face_ao[1] < 1.0f || face_ao[2] < 1.0f || face_ao[3] < 1.0f);
        // The probe merges through occlusion splits too: one quad per run is
        // the ceiling it is pricing.
        if (!has_occlusion || MeshBuilder::merge_probe()) {
            Face face;
            face.x = x;
            face.y = y;
            face.z = z_start;
            face.direction = direction;
            face.block_id = block_id;
            face.u_max = stride_xz_ - 1;
            face.v_max = (z_end - 1) - z_start;
            add_greedy_face(chunk, neighbors, face, light_key, rotation, face_ao, registry);
            return;
        }
    }

    for (int32_t cz = z_start; cz < z_end; cz += stride_xz_) {
        // Partial rebuilds: a run crossing the region boundary must not re-emit
        // the cells outside it — those are carried forward from the cache.
        if (partial_mode_ &&
            !(cz < partial_bounds_.z_max && cz + stride_xz_ > partial_bounds_.z_min)) {
            continue;
        }
        add_face(chunk, neighbors, x, y, cz, direction, block_id, registry);
    }
}

void MeshBuilder::passive_greedy_mesh_horizontal(const ChunkData& chunk, const ChunkNeighborAccessor& neighbors,
                                                 FaceDirection direction, const BlockRegistry& registry) {
    if (direction != FaceDirection::Top && direction != FaceDirection::Bottom) {
        return;
    }

    const int dir_idx = static_cast<int>(direction);
    const int32_t dx = kDirectionOffsets[dir_idx][0];
    const int32_t dy = kDirectionOffsets[dir_idx][1];
    const int32_t dz = kDirectionOffsets[dir_idx][2];

    for (int32_t s = 0; s < CHUNK_SECTIONS; s++) {
        if (chunk.is_section_all_air(s)) continue;
        int32_t y0 = s * SECTION_HEIGHT;
        int32_t y1 = y0 + SECTION_HEIGHT;
        for (int32_t y = y0; y < y1; y++) {
            const int32_t nybase = y + dy;
            for (int32_t x = 0; x < CHUNK_WIDTH; x += stride_xz_) {
                // Partial rebuilds: skip rows whose faces cannot intersect the region.
                if (partial_mode_ &&
                    !(y >= partial_bounds_.y_min && y < partial_bounds_.y_max &&
                      x < partial_bounds_.x_max && x + stride_xz_ > partial_bounds_.x_min)) {
                    continue;
                }
                int32_t merge_start = -1;
                BlockID current_block = BlockIDs::AIR;
                uint16_t current_light_key = 0;
                int current_rotation = 0;
                float current_ao[4]{};

                for (int32_t z = 0; z < CHUNK_DEPTH; z += stride_xz_) {
                    BlockID block_id = solid_at(y, z + 1, x + 1);

                    if (block_id == BlockIDs::AIR) {
                        flush_horizontal_merge(chunk, neighbors, merge_start, z, y, x, direction,
                                               current_block, current_light_key, current_rotation, current_ao, registry);
                        merge_start = -1;
                        continue;
                    }

                    // Non-mergeable blocks can't participate in greedy merging,
                    // except at LOD stride > 1 where they are treated as full cubes.
                    // Liquids are not mergeable either, whatever their shape: a merged
                    // run carries ONE top height and a liquid surface has four (see
                    // is_fluid_drawn / mesh_fluid.hpp). They are flushed and skipped
                    // here, and drawn by passive_fluid_mesh.
                    if (stride_xz_ <= 1 && (is_fluid_drawn(block_id, registry) ||
                                            !registry.get_block_fast(block_id).greedy_mergeable)) {
                        flush_horizontal_merge(chunk, neighbors, merge_start, z, y, x, direction,
                                               current_block, current_light_key, current_rotation, current_ao, registry);
                        merge_start = -1;
                        continue;
                    }

                    if (direction == FaceDirection::Top && y < CHUNK_HEIGHT - 1
                        && solid_at(y + 1, z + 1, x + 1) != BlockIDs::AIR) {
                        const BlockType& nbt = registry.get_block(solid_at(y + 1, z + 1, x + 1));
                        const BlockType& bt = registry.get_block(block_id);
                        if (nbt.is_full_cube()
                            && HasProperty(bt.properties, BlockProperty::Solid)
                            && bt.top_face_offset == 0.0f
                            && !HasProperty(nbt.properties, BlockProperty::Transparent)) {
                            flush_horizontal_merge(chunk, neighbors, merge_start, z, y, x, direction,
                                                   current_block, current_light_key, current_rotation, current_ao, registry);
                            merge_start = -1;
                            continue;
                        }
                    }

                    BlockID neighbor = neighbors.get_block(x, nybase, z);

                    bool cull = should_cull_against_neighbor(chunk, block_id, neighbor, direction, x, y, z, registry);

                    if (cull) {
                        flush_horizontal_merge(chunk, neighbors, merge_start, z, y, x, direction,
                                               current_block, current_light_key, current_rotation, current_ao, registry);
                        merge_start = -1;
                        continue;
                    }

                    int rotation = get_face_rotation(block_id, x, y, z, direction, dir_idx);
                    const uint16_t light_key = neighbors.get_light_packed(x + dx, nybase, z + dz);

                    if (merge_start != -1 && block_id == current_block
                        && (z - merge_start) < kMaxGreedyMergeDistance
                        && lights_similar_enough(light_key, current_light_key)
                        && rotation == current_rotation) {
                        float block_ao[4];
                        ao.compute_face(neighbors, registry, x, y, z, direction, block_ao, stride_xz_, true, true);
                        if (MeshBuilder::merge_probe()
                            || (block_ao[0] == current_ao[0] && block_ao[1] == current_ao[1]
                                && block_ao[2] == current_ao[2] && block_ao[3] == current_ao[3])) {
                            continue;
                        }
                        flush_horizontal_merge(chunk, neighbors, merge_start, z, y, x, direction,
                                               current_block, current_light_key, current_rotation, current_ao, registry);
                        merge_start = z;
                        current_block = block_id;
                        current_rotation = rotation;
                        current_light_key = light_key;
                        memcpy(current_ao, block_ao, sizeof(current_ao));
                        continue;
                    }

                    if (merge_start != -1) {
                        flush_horizontal_merge(chunk, neighbors, merge_start, z, y, x, direction,
                                               current_block, current_light_key, current_rotation, current_ao, registry);
                    }

                    merge_start = z;
                    current_block = block_id;
                    current_rotation = rotation;
                    current_light_key = light_key;
                    ao.compute_face(neighbors, registry, x, y, z, direction, current_ao, stride_xz_, true, true);
                }

                if (merge_start != -1) {
                    flush_horizontal_merge(chunk, neighbors, merge_start, CHUNK_DEPTH, y, x, direction,
                                           current_block, current_light_key, current_rotation, current_ao, registry);
                }
            }
        }
    }
}

} // namespace VoxelEngine
