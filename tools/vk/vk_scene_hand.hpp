#ifndef FARLANDS_VK_SCENE_HAND_HPP
#define FARLANDS_VK_SCENE_HAND_HPP

// One frame of the hand, the break chips and the third-person body, split out of
// `vk_scene.cpp` at the 500-line cap. The loop owns the state; this only steps it.

#include "core/player_events.hpp"

namespace VoxelEngine {
class BlockEditor;
class ChunkMap;
class Inventory;
}

namespace vk1 {

class Context;

namespace detail {

class BreakChips;
class Hud;
class PlayerBody;
class ThirdPersonBody;
class Viewmodel;
struct Camera;
struct EditInput;
struct FramePasses;
struct SceneResources;

// The hand's own per-frame inputs: the look's delta (its sway) and the two buttons' edges
// (its punch and its place stroke).
struct HandState {
    // This frame's mouse movement in pixels -- what `step_sway` was written for. The camera's
    // yaw/pitch delta is the same motion after sensitivity, which shrinks it ~300x and left
    // the hand nearly still.
    double look_dx = 0.0;
    double look_dy = 0.0;
    bool prev_break = false;
    bool prev_place = false;
    // The player's signals, as the game's own: a press, a place, a break, a hit taken, a
    // death, a respawn and a slot change.
    VoxelEngine::PlayerEvents events;
    // What each of those is measured against: the health, whether the body was dead, how many
    // respawns it has had, and the selected slot. -1 means no frame has been seen yet.
    int32_t last_health = 20;
    bool last_dead = false;
    int32_t last_respawns = 0;
    int32_t last_slot = -1;
    // The body's one line, the first frame it is drawn: what a still shot cannot say.
    bool body_reported = false;
};

// The frame's bundle gets the three passes and the scene pass they are built against.
void attach_hand(FramePasses& passes, SceneResources& resources, Context& context);

// The third-person camera goes back along the look ray, then the hand, the chips and the
// body step. `editor` may be null; the camera then stays at the eye.
void update_hand(Viewmodel& viewmodel, BreakChips& chips, ThirdPersonBody& body_view,
                 const VoxelEngine::Inventory& inventory, Camera& camera,
                 const PlayerBody* body, bool free_fly, double dt, EditInput& edit,
                 HandState& state, const VoxelEngine::BlockEditor* editor,
                 const Hud* hud = nullptr, const VoxelEngine::ChunkMap* world = nullptr,
                 bool pose_clone_lock = false, bool dummy_ahead = false);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_HAND_HPP
