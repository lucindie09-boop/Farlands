#ifndef FARLANDS_RENDER_POSE_MARKER_HPP
#define FARLANDS_RENDER_POSE_MARKER_HPP

// -----------------------------------------------------------------------------
// The pose clone's pivot markers, and the path debug's own two point sets.
//
// The game's half is `pose_clone_debug.cpp` and `assets/shaders/pose_pivot_marker.gdshader`: the
// K key puts a frozen clone of the player model on the aimed block, and a small bright cube goes
// at the pivot of every MeshInstance3D in it. The shader is unshaded with the depth test OFF,
// because a pivot that sits inside the body -- a shoulder, a hip, the neck -- has to stay
// visible through the geometry it belongs to.
//
// V1's body is the box rig (`vk_player_body`), so its pivots are the rig's own joints and not a
// model's node origins: the hips, the chest, the neck and the two shoulders, in blocks above the
// feet. The marker's size is the game's 2 glb units at the player's own scale, and its colour is
// the shader's bright red.
//
// The clone is frozen: the game stops the body's clip player (`skip_head_look`), and V1's clone
// holds the pose it was spawned with, so a marker stays where it was put.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "render/player_model.hpp"

#include <cmath>
#include <cstdint>

namespace VoxelEngine::pose_marker {

// One joint the box rig turns about. The names are the game's own pivots that a model has:
// `Hips`, `Spine`, `Neck`, `LeftArm`, `RightArm`.
enum class Kind : int32_t { kHips = 0, kChest, kNeck, kShoulderLeft, kShoulderRight };

// A marker's place, in the rig's own space: blocks from the feet, x to the body's right and z
// toward its face. The numbers are the body's own pivots (`render/player_model.hpp`, baked from
// `player.glb` at the game's 0.05625 blocks a glb unit): the legs swing about 0.675, the torso's
// pivot is 1.0125, and the head and both arms hang from 1.35 -- the neck and the two shoulders,
// a shoulder 0.309375 of a block out and every one of them 0.084375 toward the face.
struct Pivot {
    Kind kind;
    const char* name;
    float x;
    float y;
    float z;
};

// Read off the body's own table, so a marker can never sit anywhere the body does not turn: the
// legs' node 0, the torso's 2, the head's 5 and the arms' 3 and 4.
inline constexpr Pivot kPivots[] = {
    {Kind::kHips, "Hips", player_model::kParts[0].pivot[0], player_model::kParts[0].pivot[1],
     player_model::kParts[0].pivot[2]},
    {Kind::kChest, "Spine", player_model::kParts[2].pivot[0], player_model::kParts[2].pivot[1],
     player_model::kParts[2].pivot[2]},
    {Kind::kNeck, "Neck", player_model::kParts[5].pivot[0], player_model::kParts[5].pivot[1],
     player_model::kParts[5].pivot[2]},
    {Kind::kShoulderLeft, "LeftArm", player_model::kParts[3].pivot[0],
     player_model::kParts[3].pivot[1], player_model::kParts[3].pivot[2]},
    {Kind::kShoulderRight, "RightArm", player_model::kParts[4].pivot[0],
     player_model::kParts[4].pivot[1], player_model::kParts[4].pivot[2]},
};
inline constexpr int32_t kPivotCount = static_cast<int32_t>(sizeof(kPivots) / sizeof(kPivots[0]));

// The marker's side, in blocks: the game's `kPivotMarkerGlb` of 2 glb units at the player's
// 0.05625 scale, which is 0.1125 -- small enough to sit inside the limb it marks.
inline constexpr float kMarkerSize = 2.0f * 0.05625f;
// The shader's own colour: bright red, so a marker cannot be read as part of the body's skin.
inline constexpr float kMarkerColour[3] = {1.0f, 0.15f, 0.15f};
// The route trace's colour: the game's overlay is a cyan line of small boxes, which is not a
// colour any block in the world has.
inline constexpr float kTraceColour[3] = {0.25f, 0.85f, 0.95f};

// A pivot's world place for a clone whose feet are at `feet` and whose body is turned by `yaw`,
// in radians, the same turn the rig takes. The rig turns about the feet, so the pivot's own
// height is unchanged and only its x/z turn.
[[nodiscard]] inline farlands::Vec3 world_pivot(const Pivot& pivot, const farlands::Vec3& feet,
                                                double yaw) {
    const double c = std::cos(yaw);
    const double s = std::sin(yaw);
    const double x = static_cast<double>(pivot.x);
    const double z = static_cast<double>(pivot.z);
    return farlands::Vec3{feet.x + static_cast<float>(x * c - z * s),
                          feet.y + pivot.y,
                          feet.z + static_cast<float>(x * s + z * c)};
}

// A marker's own box, centred on its pivot: the game's cube, half a side each way.
[[nodiscard]] inline void marker_box(const farlands::Vec3& centre, farlands::Vec3& min,
                                     farlands::Vec3& max) {
    const float half = kMarkerSize * 0.5f;
    min = farlands::Vec3{centre.x - half, centre.y - half, centre.z - half};
    max = farlands::Vec3{centre.x + half, centre.y + half, centre.z + half};
}

// The path debug's own answer: which of the planner's two point sets the overlay draws. The
// game's L key toggles the raw grid against the string-pulled waypoints, and P clears the route
// when it is already showing one.
enum class Trace : int32_t { kNone = 0, kRawGrid, kWaypoints };

// The trace a key press leaves behind: `asked` is the P key, `toggled` the L key, and a route
// that is already up is cleared by P rather than planned again.
[[nodiscard]] inline Trace after_key(Trace current, bool asked, bool toggled) {
    if (asked) return current == Trace::kNone ? Trace::kRawGrid : Trace::kNone;
    if (toggled) {
        if (current == Trace::kNone) return Trace::kNone;
        return current == Trace::kRawGrid ? Trace::kWaypoints : Trace::kRawGrid;
    }
    return current;
}

// How many points a trace draws: the raw grid is one a node, the waypoints are the smoothed set.
[[nodiscard]] inline int32_t trace_points(Trace trace, int32_t nodes, int32_t waypoints) {
    if (trace == Trace::kRawGrid) return nodes;
    if (trace == Trace::kWaypoints) return waypoints;
    return 0;
}

}  // namespace VoxelEngine::pose_marker

#endif  // FARLANDS_RENDER_POSE_MARKER_HPP
