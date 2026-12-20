#include "mesh/mesh_manager_internal.hpp"

namespace VoxelEngine {
RegionCullReport MeshManager::measure_region_cull(
    const farlands::frustum::Planes& planes) const {
    RegionCullReport report;
    for (const auto& entry : far_regions) {
        const FarRegionRenderData& region = entry.second;
        if (!region.active) {
            continue;
        }
        ++report.regions;
        // The region's own box first: a region the frustum rejects draws
        // nothing, so its members are correctly culled, not wasted. Only
        // members of a VISIBLE region can be drawn wastefully.
        int32_t rx, ry, rz;
        ChunkMap::decode_chunk_key(entry.first, rx, ry, rz);
        const float region_w = static_cast<float>(region.region_size_xz * CHUNK_WIDTH);
        const float region_d = static_cast<float>(region.region_size_xz * CHUNK_DEPTH);
        const farlands::frustum::Aabb region_box{
            {rx * region_w + region_w * 0.5f, ry * CHUNK_HEIGHT + CHUNK_HEIGHT * 0.5f,
             rz * region_d + region_d * 0.5f},
            {region_w * 0.5f, CHUNK_HEIGHT * 0.5f, region_d * 0.5f}};
        if (!farlands::frustum::visible(planes, region_box)) {
            ++report.regions_off;
            continue;
        }
        ++report.regions_on;
        for (uint64_t member_key : region.active_chunk_keys) {
            int32_t cx, cy, cz;
            ChunkMap::decode_chunk_key(member_key, cx, cy, cz);
            const float wx = static_cast<float>(cx * CHUNK_WIDTH);
            const float wy = static_cast<float>(cy * CHUNK_HEIGHT);
            const float wz = static_cast<float>(cz * CHUNK_DEPTH);
            const farlands::frustum::Aabb box{
                {wx + CHUNK_WIDTH * 0.5f, wy + CHUNK_HEIGHT * 0.5f,
                 wz + CHUNK_DEPTH * 0.5f},
                {CHUNK_WIDTH * 0.5f, CHUNK_HEIGHT * 0.5f, CHUNK_DEPTH * 0.5f}};
            const bool on_screen = farlands::frustum::visible(planes, box);
            // The verts are the ones the region mesh actually carries for this
            // member: far_sources is the same cache append_stream copied.
            int64_t verts = 0;
            const auto source = region.far_sources.find(member_key);
            if (source != region.far_sources.end() && source->second) {
                verts = static_cast<int64_t>(source->second->mesh_data.vertex_count()) +
                        static_cast<int64_t>(source->second->water_mesh_data.vertex_count());
            }
            const float target = compute_chunk_detail_level(cx, cy, cz);
            const int tier = target >= 0.75f ? 0 : target >= 0.375f ? 1 :
                            target >= 0.1875f ? 2 : 3;
            ++report.members;
            if (on_screen) {
                ++report.members_on[tier];
                report.verts_on[tier] += verts;
            } else {
                ++report.members_off[tier];
                report.verts_off[tier] += verts;
            }
        }
    }
    return report;
}

} // namespace VoxelEngine
