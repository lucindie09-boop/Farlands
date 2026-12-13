#ifndef FARLANDS_VK_POSE_TOOLS_HPP
#define FARLANDS_VK_POSE_TOOLS_HPP

// -----------------------------------------------------------------------------
// Brief 44's pose half: the clone's pivot markers, the path debug's trace and the dummy's
// knockback. The rules are `render/pose_marker.hpp`, `engine/dummy_knockback.hpp` and
// `ui/pose_clone_page.hpp`; this pair only draws them and prints what a run can check.
//
// What V1 does not have: the clone body itself. The markers are drawn for a body the caller
// names, and no V1 body stands on the ground yet, so a run prints the rules' numbers rather than
// a clone's.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "render/pose_marker.hpp"

#include <cstdint>
#include <vector>

namespace vk1 {

class Overlay;

namespace detail {

// One marker's box, in blocks: the rule's own cube round a pivot.
struct MarkerBox {
    farlands::Vec3 min;
    farlands::Vec3 max;
};

// The clone's markers as geometry, one box a joint, for a body whose feet are at `feet` and whose
// body is turned by `yaw`. Fills up to `max_boxes` and returns how many; the demo prints them, so
// the drawer and the run read the same boxes.
int32_t pose_marker_boxes(const farlands::Vec3& feet, double yaw, MarkerBox* out, int32_t max_boxes);

// The clone's pivot markers: one wire box a joint, at the rig's own pivots for a body whose feet
// are at `feet` and whose body is turned by `yaw`.
void draw_pose_markers(Overlay& overlay, const farlands::Vec3& feet, double yaw);

// The path debug's trace: one small wire box a point, in the trace's own cyan.
void draw_route_trace(Overlay& overlay, const std::vector<farlands::Vec3>& points);

// `--pose-tools-demo`: the rules' own numbers, printed with no window and no device.
int run_pose_tools_demo();

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_POSE_TOOLS_HPP
