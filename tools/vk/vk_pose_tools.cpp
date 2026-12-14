// Brief 44's pose adapters: the clone's pivot markers, the path debug's trace and the demo that
// prints the rules. See vk_pose_tools.hpp.

#include "tools/vk/vk_pose_tools.hpp"

#include "engine/dummy_knockback.hpp"
#include "tools/vk/vk_overlay.hpp"
#include "tools/vk/vk_pose_clone.hpp"
#include "ui/pose_clone_page.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace marker = VoxelEngine::pose_marker;
namespace dummy = farlands::engine::dummy;
namespace page = farlands::ui::pose_clone;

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

int run_pose_tools_demo() {
    // --- the clone's markers --------------------------------------------------
    const farlands::Vec3 feet{10.0f, 64.0f, -3.0f};
    std::printf("[v1] pivots: %d markers, %.4f blocks a side, colour %.2f,%.2f,%.2f\n",
                static_cast<int>(marker::kPivotCount), static_cast<double>(marker::kMarkerSize),
                static_cast<double>(marker::kMarkerColour[0]),
                static_cast<double>(marker::kMarkerColour[1]),
                static_cast<double>(marker::kMarkerColour[2]));
    for (int32_t i = 0; i < marker::kPivotCount; ++i) {
        const marker::Pivot& pivot = marker::kPivots[i];
        const farlands::Vec3 at = marker::world_pivot(pivot, feet, 0.0);
        std::printf("[v1] pivot: %s at %.2f,%.2f,%.2f (world %.2f,%.2f,%.2f)\n", pivot.name,
                    static_cast<double>(pivot.x), static_cast<double>(pivot.y),
                    static_cast<double>(pivot.z), static_cast<double>(at.x),
                    static_cast<double>(at.y), static_cast<double>(at.z));
    }
    const farlands::Vec3 turned = marker::world_pivot(marker::kPivots[3], feet, 1.5707963267948966);
    std::printf("[v1] pivot: a quarter turn puts LeftArm at %.2f,%.2f,%.2f\n",
                static_cast<double>(turned.x), static_cast<double>(turned.y),
                static_cast<double>(turned.z));
    std::printf("[v1] clone: %s, %d markers, the box rig\n", page::kFrozen ? "frozen" : "moving",
                static_cast<int>(marker::kPivotCount));
    // The boxes the drawer pushes, built by the same call it uses, so the run and the frame agree.
    MarkerBox drawn[marker::kPivotCount];
    const int32_t boxes = pose_marker_boxes(feet, 0.0, drawn, marker::kPivotCount);
    std::printf("[v1] pose: %d markers drawn as wire boxes, %.4f blocks wide; Hips from "
                "%.3f,%.3f,%.3f to %.3f,%.3f,%.3f\n",
                boxes, static_cast<double>(marker::kMarkerSize),
                static_cast<double>(drawn[0].min.x), static_cast<double>(drawn[0].min.y),
                static_cast<double>(drawn[0].min.z), static_cast<double>(drawn[0].max.x),
                static_cast<double>(drawn[0].max.y), static_cast<double>(drawn[0].max.z));

    // --- the clone body -------------------------------------------------------
    // A live body, walking and aimed up, then a clone of it: the still has to keep the pose the
    // player was in, so the player takes another step afterwards and the clone must not follow.
    ThirdPersonBody live;
    live.update(0.5, feet.x, feet.y, feet.z, 0.5f, 0.2f, 3.0f, true);
    live.set_held(1);
    const double frozen_phase = live.phase();
    const double frozen_swing = live.swing();
    const bool placed = pose_clone_toggle(live, feet, 0.5f, 0.2f);
    live.update(0.25, feet.x, feet.y, feet.z, 1.0f, -0.4f, 4.0f, true);
    const bool still = placed && pose_clone_phase() == frozen_phase &&
                       pose_clone_swing() == frozen_swing;
    const farlands::Vec3 clone_at = pose_clone_feet();
    std::printf("[v1] clone: %s at %.2f,%.2f,%.2f, %d boxes and %d pivot cubes\n",
                pose_clone_alive() ? "frozen" : "absent", static_cast<double>(clone_at.x),
                static_cast<double>(clone_at.y), static_cast<double>(clone_at.z),
                pose_clone_box_count(), pose_clone_joint_count());
    std::printf("[v1] clone: phase %.4f and swing %.4f kept while the player walked on (%s)\n",
                pose_clone_phase(), pose_clone_swing(), still ? "matches" : "moved");
    pose_clone_clear();

    // --- the dummy's knockback ------------------------------------------------
    const farlands::Vec3 victim{2.0f, 64.0f, 0.0f};
    const farlands::Vec3 attacker{0.0f, 64.0f, 0.0f};
    const dummy::Hit hit = dummy::hit_by(dummy::Motion{}, 0, victim, attacker, dummy::Motion{}, {});
    std::printf("[v1] dummy: a punch from 0,64,0 on 2,64,0 -> motion %.2f,%.2f,%.2f, window %d\n",
                hit.motion.x, hit.motion.y, hit.motion.z, static_cast<int>(hit.hurt_ticks));
    const dummy::Hit resisted =
        dummy::hit_by(dummy::Motion{}, 11, victim, attacker, dummy::Motion{}, {});
    std::printf("[v1] dummy: the next punch 11 ticks in is %s\n",
                resisted.resisted ? "resisted" : "landed");
    const dummy::Motion grounded = dummy::drag(hit.motion, true);
    const dummy::Motion airborne = dummy::drag(hit.motion, false);
    std::printf("[v1] dummy: one tick on the ground -> %.3f,%.3f,%.3f; in the air -> "
                "%.3f,%.3f,%.3f\n",
                grounded.x, grounded.y, grounded.z, airborne.x, airborne.y, airborne.z);
    const dummy::Motion bonus = dummy::sprint_bonus(true, 0.0);
    const dummy::Hit sprinted =
        dummy::hit_by(dummy::Motion{}, 0, victim, attacker, bonus, {});
    std::printf("[v1] dummy: a sprinting hit launches %.2f up and %.2f along the facing\n",
                sprinted.motion.y, sprinted.motion.z);

    // --- the path debug -------------------------------------------------------
    marker::Trace trace = marker::Trace::kNone;
    trace = marker::after_key(trace, true, false);
    const int32_t raw = marker::trace_points(trace, 40, 9);
    trace = marker::after_key(trace, false, true);
    const int32_t smoothed = marker::trace_points(trace, 40, 9);
    const marker::Trace cleared = marker::after_key(trace, true, false);
    std::printf("[v1] path: P plans %d nodes; L switches to %d waypoints; P again clears (%s)\n",
                raw, smoothed, cleared == marker::Trace::kNone ? "off" : "on");

    // --- the page -------------------------------------------------------------
    std::printf("[v1] page: %d rows", static_cast<int>(page::kEntryCount));
    for (int32_t i = 0; i < page::kEntryCount; ++i) {
        std::printf(" (%s)", page::kEntries[i].label);
    }
    std::printf("\n");
    std::fflush(stdout);
    return 0;
}

} // namespace detail
} // namespace vk1
