#ifndef FARLANDS_VK_SCENE_HAND_HPP
#define FARLANDS_VK_SCENE_HAND_HPP

// One frame of the hand, the break chips and the third-person body, split out of
// `vk_scene.cpp` at the 500-line cap. The loop owns the state; this only steps it.

#include "core/player_events.hpp"

#include "ui/boot_phase.hpp"

namespace VoxelEngine {
class BlockEditor;
class ChunkMap;
class Inventory;
}

namespace VoxelEngine {
class ItemDrops;
struct MobBody;
class MobSim;
class MobTarget;
class MobSpawner;
struct ItemDrop;
} // namespace VoxelEngine

namespace vk1 {

class Context;
class EnvironmentBuffer;
class Overlay;
class Window;

namespace detail {
using VoxelEngine::ItemDrops;
using VoxelEngine::MobBody;
using VoxelEngine::MobSim;
using VoxelEngine::MobTarget;
using VoxelEngine::MobSpawner;
using VoxelEngine::ItemDrop;


class BreakChips;
class CloudPass;
class Environment;
class Hud;
class Launcher;
class PlayerBody;
class StreamedWorld;
class ThirdPersonBody;
class Viewmodel;
struct Camera;
struct EditInput;
struct FramePasses;
struct FrameScripts;
struct Options;
struct PasteScript;
struct SceneBounds;
struct SceneResources;
struct AimResult;

// The hand's own per-frame inputs: the look's delta (its sway) and the break button's edge
// (its punch; the place stroke answers the use signals, not a button).
struct HandState {
    // This frame's mouse movement in pixels -- what `step_sway` was written for. The camera's
    // yaw/pitch delta is the same motion after sensitivity, which shrinks it ~300x and left
    // the hand nearly still.
    double look_dx = 0.0;
    double look_dy = 0.0;
    bool prev_break = false;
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

// The pose clone's three keys (`pose_clone_debug.cpp:62-77`, `tool_loader.cpp`), edges
// tracked inside so the driver calls this once a frame: K toggles the frozen body, P plans
// a route from it to the player -- or clears the route when one is up -- and L flips the
// overlay between grid and waypoints. P with F3 held belongs to the debug screen.
void update_pose_clone_keys(Window* window, Hud& hud, const VoxelEngine::ChunkMap* world,
                            const PlayerBody* body, Camera& camera,
                            ThirdPersonBody& clone_body);

// The frame's environment step: the held item's light claim, the glow's position at the
// body's feet, the clock's advance and the two uniform pushes the sky and clouds read.
// `view_projection` is this frame's world-to-clip matrix, written into the same upload:
// the chunk and water shaders take it from the environment rather than a per-draw push.
void update_frame_environment(Environment& env, EnvironmentBuffer& buffer, CloudPass& clouds,
                               double dt, const Camera& camera, const PlayerBody* body,
                               bool free_fly, const VoxelEngine::Inventory& inventory,
                               Launcher* launcher, const float view_projection[16]);

// Everything the loop does to the streamed world in one frame: the edit pass and the goblin
// key, the world's own tick, the scripted steps, the drops' pickup and fly-in, the mobs'
// tick, the debug marks, the pond's one pour, and the bounds and boot rows the run prints.
// `aim` keeps its value on a frame the edit pass did not run, as the loop's own did.
struct StreamedTick {
    Hud* hud = nullptr;
    Window* window = nullptr;
    StreamedWorld* world = nullptr;
    VoxelEngine::Inventory* inventory = nullptr;
    Camera* camera = nullptr;
    PlayerBody* body = nullptr;
    const Options* options = nullptr;
    int32_t held_block = 0;
    double now = 0.0;
    double dt = 0.0;
    uint32_t frame = 0;
    EditInput* edit_input = nullptr;
    MobSim* mobs = nullptr;
    Overlay* overlay = nullptr;
    PasteScript* paste = nullptr;
    ItemDrops* drops = nullptr;
    FrameScripts* scripts = nullptr;
    SceneBounds* bounds = nullptr;
    bool title_up = false;
    farlands::ui::BootPhase* boot_phase = nullptr;
    bool* pond_done = nullptr;
    // The hand the drop punches (`Hotbar::drop_selected` calls the viewmodel's `punch`).
    Viewmodel* viewmodel = nullptr;
    ThirdPersonBody* body_view = nullptr;
};
void streamed_world_tick(StreamedTick& tick, AimResult& aim);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_HAND_HPP
