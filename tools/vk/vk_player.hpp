#ifndef FARLANDS_VK_PLAYER_HPP
#define FARLANDS_VK_PLAYER_HPP

// -----------------------------------------------------------------------------
// V1's player body: the game's own `PlayerSim`, driven from the keyboard.
//
// Nothing about the movement is V1's. Gravity, the ground and air accelerations,
// the friction, the sprint and sneak multipliers, stepping, jumping, swimming,
// the fall-distance bookkeeping and the 20 Hz fixed tick with its interpolated
// render position all come from `engine/player_controller.hpp`, which is the same
// class the Godot node ticks (src/godot_bindings/player_controller_*). V1 supplies
// three things: a `PlayerInput` built from the keyboard, a `CollisionResolver` over
// the world it already streams, and the camera the eye goes into.
//
// That is the point of it: "the physics match the game exactly" is not a claim to
// be tested by comparing two implementations, so there is only one.
//
// Input is the action map's (vk_actions.hpp): move_forward/back/left/right, jump, sprint and
// sneak are read as actions, so a rebinding or another input source changes what they mean
// without this file changing. The arrow keys still turn the view (vk_camera.cpp's
// `update_look`), which is a look and not one of the game's bindable actions.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/chunk_map.hpp"
#include "engine/player_damage.hpp"
#include "ui/vitals_bar.hpp"
#include "engine/player_controller.hpp"
#include "tools/vk/vk_scene.hpp"

namespace vk1 {
class Window;
class ActionMap;
}

namespace vk1 {
namespace detail {

class PlayerBody {
public:
    // The eye follows the body from the first frame, so `spawn` sets both the body
    // and the camera it will drive.
    PlayerBody();

    // Drops the body at `feet` with no velocity. The caller places that point; a
    // body spawned inside rock stays wedged, which is what the first run of this did
    // at y = 300.
    void spawn(const farlands::Vec3& feet);
    // Drops it on the ground: scans `map` down from the TOP OF THE WORLD for the first
    // solid block under (x, z) and puts the feet on top of it. From the top and not
    // from the camera's own height, which is the bug the first version had: the start
    // height was inside a hill, so the body spawned in rock and every tick pushed it
    // back to where it stood. False when the column holds nothing solid -- an ocean, or
    // a world still filling -- and the body then waits, unspawned, for the caller to ask
    // again. Until it is spawned `step` does nothing.
    //
    // The last block of the scan is the one that matters: the feet go one block above
    // the cell the scan named, and then UP again until the body's own box is clear,
    // tested with the resolver the physics uses. Placing the feet by arithmetic alone
    // put the body inside geometry, where every tick pushed it back and it could neither
    // walk, jump nor fall -- which is what the first run of this measured.
    bool spawn_on_ground(const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
                         float x, float z);
    [[nodiscard]] bool spawned() const { return spawned_; }

    // One frame: build the input from the keyboard and this frame's yaw, tick the
    // body against the world, and write the interpolated eye into `camera`.
    void step(const ActionMap& actions, float yaw, double delta, Camera& camera,
              VoxelEngine::CollisionResolver& resolver);

    // The same step with the input given rather than read: what `--player-demo` uses
    // to walk and jump on its own. It is the same `PlayerSim` call underneath, so a
    // scripted run exercises the path a key press exercises.
    void step_with_input(const VoxelEngine::PlayerInput& input, double delta, Camera& camera,
                         VoxelEngine::CollisionResolver& resolver);

    // One frame of the player, whichever way it is driven: spawn it on the ground the
    // first frame the world has ground under it, then walk it from the keyboard or from
    // the demo script, and report where it got to. All of it lives here rather than in
    // the driver because the driver is at its line cap and this is the player's own
    // business.
    struct DriveOptions {
        bool demo = false;
        float demo_yaw = 0.0f;  // radians
        // True once the streamer's fill has settled. The spawn waits for it: a scan of
        // a world that is still arriving finds a column whose top blocks are not there
        // yet, and the body then starts inside rock that lands on top of it -- it
        // could neither walk nor jump, which is exactly what was measured.
        bool world_settled = false;
        // Half-hearts taken the frame it spawns, for a run that has to see the bars or a death.
        float start_damage = 0.0f;
        // Breath at spawn, in ticks, for a run that has to see the bubble row (`--air 120`).
        int32_t start_air = -1;
    };
    void drive(Window* window, const ActionMap& actions, double now, double delta, Camera& camera,
               const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
               const DriveOptions& options);

    // One hit, through the game's own chain (`engine/player_damage.hpp`): the amount goes in as
    // half-hearts, the reductions run with no armor and no potion (the same defaults the player
    // node starts from), and the answer is subtracted from health exactly as the node does.
    // Returns what the health lost.
    int32_t hurt(float half_hearts, VoxelEngine::DamageKind kind = VoxelEngine::DamageKind::Generic);

    // Half-hearts, and the breath in ticks (the sim's own clock). 0 health is a dead body: the
    // caller shows the screen and stops the input, which is the node's own gate.
    [[nodiscard]] int32_t health() const { return health_; }
    [[nodiscard]] int32_t air_ticks() const { return sim_.get_air_ticks(); }
    [[nodiscard]] int32_t max_air() const { return VoxelEngine::PlayerSim::MAX_AIR; }
    [[nodiscard]] bool dead() const { return health_ <= 0; }

    // What the body was doing when the run ended. A screenshot cannot say whether it
    // was standing on the ground or falling through the sky, and "the physics match"
    // is exactly that question.
    void print_summary() const;

    [[nodiscard]] farlands::Vec3 position() const { return sim_.get_position(); }
    [[nodiscard]] farlands::Vec3 velocity() const { return sim_.get_velocity(); }
    [[nodiscard]] bool on_floor() const { return sim_.is_on_floor(); }
    [[nodiscard]] bool in_water() const { return sim_.is_in_water(); }
    [[nodiscard]] bool sneaking() const { return sim_.is_sneaking(); }
    [[nodiscard]] uint64_t ticks() const { return sim_.get_tick_count(); }
    // The state's name, for the run's own line: what the body believes it is doing
    // is the one thing a screenshot cannot show.
    [[nodiscard]] const char* state_name() const;

private:
    VoxelEngine::PlayerSim sim_;
    bool spawned_ = false;
    bool spawned_reported_ = false;
    double demo_start_ = 0.0;
    uint64_t demo_printed_tick_ = 0;
    // Half-hearts left, 20 at the start: `PlayerController`'s own maximum.
    int32_t health_ = farlands::ui::vitals::kMaxHealth;
    farlands::Vec3 run_start_{};
    bool jump_started_ = false;
    float jump_start_y_ = 0.0f;
    float jump_peak_y_ = 0.0f;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_PLAYER_HPP
