#ifndef FARLANDS_VK_POSE_CLONE_HPP
#define FARLANDS_VK_POSE_CLONE_HPP

// -----------------------------------------------------------------------------
// The pose clone's body: a frozen copy of the player's pose, standing where the tool puts it,
// with one bright cube at each rig joint.
//
// The game's half is `pose_clone_debug.cpp`: the K key puts a frozen copy of the player model on
// the aimed block, and a small bright cube goes at the pivot of every node in it. The rules are
// `render/pose_marker.hpp` (the pivots and their cubes) and `ui/pose_clone_page.hpp` (the rows);
// this file is the third piece the tool needs, the body itself.
//
// V1's body is `ThirdPersonBody` (`vk_player_body.hpp`), which is already the six boxes of
// `assets/models/player.glb` turned about their own joints. A clone is a COPY of that object at
// the instant it is asked for -- the whole pose, not a pointer to the player's -- which is what
// makes it a still: the player walks on, the burnout clock keeps running, and the clone keeps
// the frame it was taken in, exactly as the game's `skip_head_look` freeze does.
//
// It is drawn through the Overlay's world triangles, like the body it copies, so it costs no
// pipeline of its own and terrain hides it as it hides any other geometry.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "src/client/player/vk_player_body.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace VoxelEngine {
class ChunkMap;
}

namespace vk1 {

class Overlay;
class SkinPass;

namespace detail {

// One clone at a time, as the game's K has: spawn puts one down, a second press takes it away.
class PoseClone {
public:
    // Freezes `body` where it stands at this instant and puts the copy's feet at `feet`, turned
    // by `yaw` and looking at `pitch`. The copy carries the player's own phase, swing, strike
    // clock, aim pitch and held block, so a clone taken mid-stride or mid-punch keeps that
    // frame. False when a clone is already up, which the caller answers by clearing it: that is
    // the game's toggle, not an error.
    //
    // `yaw` and `pitch` are passed rather than read because the body has no getter for either,
    // and they are the two numbers the caller already fed it this frame (the camera's yaw and
    // the aim's pitch, `vk_scene_hand.cpp`).
    bool spawn(const ThirdPersonBody& body, const farlands::Vec3& feet, float yaw, float pitch);

    void clear() {
        body_.reset();
        // A clone gone takes its route's markers with it: `draw` early-outs on no body, so a
        // path left marked "up" would only make the next P a clear instead of a plan.
        path_cells_.clear();
        path_points_.clear();
        path_truncated_ = false;
        show_path_waypoints_ = false;
    }

    [[nodiscard]] bool alive() const { return body_.has_value(); }
    [[nodiscard]] farlands::Vec3 feet() const { return feet_; }
    [[nodiscard]] float yaw() const { return yaw_; }
    // The frozen pose's own two numbers, so a run can show that the clone did not follow the
    // player it was copied from.
    [[nodiscard]] double phase() const { return body_ ? body_->phase() : 0.0; }
    [[nodiscard]] double swing() const { return body_ ? body_->swing() : 0.0; }

    // The body's boxes, then the pivot cubes, then the path's cells or waypoints. The cubes go
    // LAST because the overlay's pipeline tests depth and writes none: that is what lets a cube
    // inside the body -- a shoulder, a hip, the neck -- read through it, which is the whole
    // point of the markers and the reason the game's marker shader has its depth test off.
    void draw(Overlay& overlay, SkinPass& skins, const farlands::Vec3& eye) const;

    // The path tool (`pose_clone_debug.cpp`): P asks the planner for a route from the clone's
    // feet to `player_feet`, a second P clears it, L flips the drawing between the route's
    // grid cells and its waypoints. V1's planner is synchronous, so the answer is here on
    // return rather than on a job id; `plan_route` bounds nodes, so there is no truncated flag
    // to carry -- an empty route is the failure word.
    bool plan_path(const VoxelEngine::ChunkMap& map, const farlands::Vec3& player_feet);
    void toggle_path_waypoints();
    void clear_path();
    [[nodiscard]] bool has_path() const { return !path_points_.empty(); }

private:
    std::optional<ThirdPersonBody> body_;
    farlands::Vec3 feet_{};
    float yaw_ = 0.0f;
    // The planned route, kept as the game's two lists are: `path_cells_` the grid nodes (the
    // waypoints' own cells, deduplicated) and `path_points_` the waypoints themselves. L picks
    // which one `draw` shows; the game picks between its planner's `nodes` and `waypoints`.
    std::vector<farlands::Vec3> path_cells_;
    std::vector<farlands::Vec3> path_points_;
    bool show_path_waypoints_ = false;
    // A budget ran out mid-plan: the game's partial-route colour takes over both point sets.
    bool path_truncated_ = false;
};

// The tool's own clone, shared by the frame loop and the demo the way the liquid strip's state
// is: the game's K spawns one and a second K takes it away, so exactly one lives here. This is
// the K key's own entry: true when a clone was put down, false when the press took the one that
// was up away.
bool pose_clone_toggle(const ThirdPersonBody& body, const farlands::Vec3& feet, float yaw,
                       float pitch);
void pose_clone_clear();
[[nodiscard]] bool pose_clone_alive();
[[nodiscard]] farlands::Vec3 pose_clone_feet();
[[nodiscard]] double pose_clone_phase();
[[nodiscard]] double pose_clone_swing();
// Draw the clone and its markers. One call in the world's pass, after the mobs and before the
// marks that sit over the world (`vk_frame_passes.cpp`).
void pose_clone_draw(Overlay& overlay, SkinPass& skins, const farlands::Vec3& eye);
// The path keys' entries (`pose_clone_debug.cpp:65-77`): P plans clone->player when a clone
// stands and no path is up, and clears the path when one is -- the game's toggle. L flips the
// drawing between grid cells and waypoints and answers false when there is no path to flip.
bool pose_clone_path_plan(const VoxelEngine::ChunkMap& map, const farlands::Vec3& player_feet);
bool pose_clone_path_toggle();
// The rig's own counts, for the run's line: six boxes (`render/player_model.hpp`) and the five
// joints `render/pose_marker.hpp` marks.
[[nodiscard]] int32_t pose_clone_box_count();
[[nodiscard]] int32_t pose_clone_joint_count();

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_POSE_CLONE_HPP
