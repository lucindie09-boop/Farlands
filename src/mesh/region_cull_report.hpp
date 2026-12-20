#ifndef FARLANDS_REGION_CULL_REPORT_HPP
#define FARLANDS_REGION_CULL_REPORT_HPP

#include <cstdint>

namespace VoxelEngine {

// One-shot diagnostic for the region cull question: for every ACTIVE far
// region, tests each member chunk's own box against the frame's frustum
// planes and reports members and merged-mesh vertices split by detail tier
// and by whether the member's own box would have passed. The off-frustum
// side is the geometry the region's coarse AABB draws that per-chunk
// culling would have rejected -- the price of merging, measured.
struct RegionCullReport {
    int32_t regions = 0;
    int32_t regions_on = 0;   // active regions whose own box passes the frustum
    int32_t regions_off = 0;  // culled at region level: members not drawn at all
    int32_t members = 0;      // members of frustum-visible regions only
    int32_t members_on[4] = {0, 0, 0, 0};   // full, mid, far, far2
    int32_t members_off[4] = {0, 0, 0, 0};
    int64_t verts_on[4] = {0, 0, 0, 0};
    int64_t verts_off[4] = {0, 0, 0, 0};
};

} // namespace VoxelEngine

#endif // FARLANDS_REGION_CULL_REPORT_HPP
