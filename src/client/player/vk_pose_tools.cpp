// Brief 44's pose adapters: the clone's pivot markers and the path debug's trace. See
// vk_pose_tools.hpp. The demo that prints the rules is `--pose-tools-demo`, a probe in
// src/client/probes/vk_pose_tools_demo.cpp.

#include "src/client/player/vk_pose_tools.hpp"

#include "src/client/render/vk_overlay.hpp"

#include <cstdint>
#include <vector>

namespace vk1 {
namespace detail {

namespace marker = VoxelEngine::pose_marker;

namespace {

// The trace's own box: a quarter of a block a side, so a route reads as a dotted line rather
// than as a wall of cubes.
constexpr float kTraceSize = 0.25f;

} // namespace

int32_t pose_marker_boxes(const farlands::Vec3& feet, double yaw, MarkerBox* out, int32_t max_boxes) {
    if (out == nullptr || max_boxes <= 0) return 0;
    const int32_t count = marker::kPivotCount < max_boxes ? marker::kPivotCount : max_boxes;
    for (int32_t i = 0; i < count; ++i) {
        const farlands::Vec3 at = marker::world_pivot(marker::kPivots[i], feet, yaw);
        marker::marker_box(at, out[i].min, out[i].max);
    }
    return count;
}

void draw_pose_markers(Overlay& overlay, const farlands::Vec3& feet, double yaw) {
    MarkerBox boxes[marker::kPivotCount];
    const int32_t count = pose_marker_boxes(feet, yaw, boxes, marker::kPivotCount);
    for (int32_t i = 0; i < count; ++i) {
        overlay.add_box_outline(boxes[i].min, boxes[i].max, marker::kMarkerColour);
    }
}

void draw_route_trace(Overlay& overlay, const std::vector<farlands::Vec3>& points) {
    const float half = kTraceSize * 0.5f;
    for (const farlands::Vec3& point : points) {
        const farlands::Vec3 min{point.x - half, point.y - half, point.z - half};
        const farlands::Vec3 max{point.x + half, point.y + half, point.z + half};
        overlay.add_box_outline(min, max, marker::kTraceColour);
    }
}

} // namespace detail
} // namespace vk1
