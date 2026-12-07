#ifndef FARLANDS_GODOT_BINDINGS_DUMMY_HPP
#define FARLANDS_GODOT_BINDINGS_DUMMY_HPP

#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>

namespace VoxelEngine {
class ChunkManager;
}

// Vanilla 1.8.8-accurate combat physics for the K-key pose clone ("dummy").
//
// Implements the documented vanilla living-entity combat movement -- gravity, drag, knockback and
// hit throttling -- in blocks/tick at 20 tps:
//
// Per tick:
//   - The horizontal drag factor is read from the PRE-MOVE on-ground state: 0.546 (standard block
//     slipperiness 0.6 x 0.91) when grounded, 0.91 in air. Vanilla reads it before moving, so the
//     first tick of a knockback keeps ground friction instead of instantly switching to air drag.
//   - Moving is `ChunkManager.resolve_voxel_collision`, the same resolver the player uses.
//     Collided axes have their velocity zeroed (horizontal axes on wall hits, the vertical axis on
//     landing/ceiling hits).
//   - gravity: motion.y -= 0.08
//   - vertical drag: motion.y *= 0.98
//   - horizontal drag: motion.x/z *= the pre-move factor above
//   - |motion| < 0.005 on any axis is zeroed (per-tick velocity cull).
//
// Base knockback on hit:
//   - halves the current velocity on every axis
//   - adds 0.4 blocks/tick horizontally, pointing directly away from the attacker along the two
//     entities' actual x/z positions (not the attacker's facing)
//   - adds 0.4 blocks/tick upward, capped at 0.4
//
// Hit throttling (i-frames): a full hit opens a 20-tick hurt-resistance window; hits landing while
// more than 10 ticks remain are fully resisted (no damage, no knockback). Every punch deals equal
// damage, so resisted hits are no-ops and knockback lands at most once per ~10 ticks (0.5 s) no
// matter how fast the player clicks.
//
// The player's own receiving model lives in C++ (src/engine/player_damage.hpp and PlayerSim in
// player_controller.*): the same 20/10 window, the same base 0.4 knockback, and the reduction
// chain. The constants below mirror it and must stay in step with kHurtResistTime /
// kHurtResistWindow and KNOCKBACK_SPEED.
//
// Sprint bonus: a sprinting attacker adds 0.5 blocks/tick along their facing plus 0.1 upward on top
// of the base knockback, applied after it with no re-cap, so the victim inherits the attacker's
// forward momentum. Walking adds nothing in vanilla.
//
// Movement/collision is resolved by the engine's CollisionResolver (the same code path the player
// uses), which implements vanilla's axis-separated swept collision against each block's real
// collision boxes, Y-first then the larger horizontal axis, with the grounded state from a floor
// probe -- step_height 0, so a knocked entity never auto-steps up (vanilla knockback behavior).
//
// The node origin is the entity's feet (position = feet center), matching the player sim convention
// and the 0.6 x 1.8 x 0.6 vanilla player box used by the punch raycast in PlayerController.
//
// Rendering is interpolated like the player sim: physics advances in 20 Hz ticks, then each rendered
// frame lerps between the previous and current tick positions by the accumulator fraction, so
// motion stays smooth at any FPS.
//
// Ported from scripts/dummy.gd, which the clone tool used to hang on a bare Node3D with
// `set_script`. The class name, `apply_knockback`'s signature, `_ready`, `_physics_process` and
// `_tick` are the script's, because the punch reaches the body through `Node::call`, and the two
// prints are kept verbatim. Two things changed and neither is visible: the chunk manager is held as
// an instance ID (`cached_node.hpp`) instead of a pointer the script read once and kept past a
// scene rebuild, and the tick calls the resolver's typed C++ method rather than going through the
// Variant Dictionary a bound method of the same class built.
class Dummy : public godot::Node3D {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) -- GDCLASS macro generates operator=
    GDCLASS(Dummy, godot::Node3D)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // Vanilla physics constants (blocks / tick at 20 tps).
    static constexpr double kTickRate = 20.0;
    static constexpr double kTick = 1.0 / kTickRate;
    static constexpr double kWidth = 0.6;   // vanilla player box width
    static constexpr double kHeight = 1.8;  // vanilla player box height
    static constexpr double kGravity = 0.08;
    static constexpr double kDragAir = 0.91;
    // 0.546 -- standard block slipperiness * 0.91.
    static constexpr double kDragGround = 0.6 * 0.91;
    static constexpr double kVerticalDrag = 0.98;
    static constexpr double kVelocityCutoff = 0.005;  // vanilla per-tick velocity cull
    static constexpr double kKnockbackSpeed = 0.4;    // vanilla base knockback (blocks/tick)
    // Vanilla hurt resistance (i-frames): a full hit opens a 20-tick window; a hit while more than
    // 10 ticks remain is fully resisted.
    static constexpr int32_t kMaxHurtResistantTime = 20;
    static constexpr int32_t kHurtResistWindow = 10;
    // Ticks of catch-up a stalled frame may run (window minimized, a long stall): more than a few
    // is a body that teleports through the tick budget.
    static constexpr double kCatchUpTicks = 5.0;

    Dummy();
    ~Dummy() override = default;

    static void _bind_methods();

    void _ready() override;
    void _physics_process(double delta) override;

    // One 20 Hz step. Public because it is what the accumulator runs and a probe that wants to
    // drive a body by hand would call.
    void tick();

    // Base vanilla 1.8.8 knockback, called by PlayerController when the player punches the dummy.
    // `attacker_position` is the attacker's feet position; the knockback direction is from the
    // entities' actual x/z positions, not the attacker's facing:
    //   motion -= horizontal(attacker - victim) / dist * 0.4
    // i.e. the dummy is pushed directly AWAY from the attacker along the line between the two
    // entities' positions. `damage` is the attacker's swing, which this body does not use: the
    // clone is a physics stand-in with no health, and it carries the number only so the punch has
    // one signature for every body it lands on.
    void apply_knockback(const godot::Vector3& attacker_position,
                         const godot::Vector3& extra_velocity, double damage);

    // The script's own fields, under the script's own names, read-only.
    [[nodiscard]] godot::Vector3 get_motion_p() const { return motion_; }
    [[nodiscard]] bool get_on_ground_p() const { return on_ground_; }
    [[nodiscard]] godot::Vector3 get_pos_p() const { return pos_; }
    [[nodiscard]] godot::Vector3 get_prev_pos_p() const { return prev_pos_; }
    [[nodiscard]] int32_t get_hurt_resistant_ticks_p() const { return hurt_resistant_ticks_; }
    [[nodiscard]] double get_accum_p() const { return accum_; }

private:
    // The world, resolved by instance ID on every use: it cannot dangle, and an ID that no longer
    // resolves is re-resolved from the scene once -- which is the "no world" early return the
    // script had, without the pointer it kept past a scene rebuild.
    [[nodiscard]] VoxelEngine::ChunkManager* chunk_manager();

    // The body box the resolver sweeps: the player's own, which is the one the punch raycast tests.
    [[nodiscard]] static godot::Vector3 body_box();

    uint64_t chunk_manager_id_ = 0;
    godot::Vector3 motion_;  // blocks/tick
    bool on_ground_ = false;
    int32_t hurt_resistant_ticks_ = 0;
    double accum_ = 0.0;
    // Tick-simulated feet position and the position at the start of the most recently completed
    // tick (the interpolation pair; see _physics_process).
    godot::Vector3 pos_;
    godot::Vector3 prev_pos_;
};

#endif // FARLANDS_GODOT_BINDINGS_DUMMY_HPP
