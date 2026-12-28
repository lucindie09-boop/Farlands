#ifndef FARLANDS_VK_PLAYER_HPP
#define FARLANDS_VK_PLAYER_HPP

// -----------------------------------------------------------------------------
// V1's player body: the shared `PlayerSim`, driven from the keyboard.
//
// Nothing about the movement is V1's. Gravity, the ground and air accelerations,
// the friction, the sprint and sneak multipliers, stepping, jumping, swimming,
// the fall-distance bookkeeping and the 20 Hz fixed tick with its interpolated
// render position all come from `engine/player_controller.hpp`, the one
// implementation the client drives. V1 supplies three things: a `PlayerInput`
// built from the keyboard, a `CollisionResolver` over the world it already
// streams, and the camera the eye goes into.
//
// That is the point of it: "the physics match" is not a claim to be tested by
// comparing two implementations, so there is only one.
//
// Input is the action map's (vk_actions.hpp): move_forward/back/left/right, jump, sprint and
// sneak are read as actions, so a rebinding or another input source changes what they mean
// without this file changing. The arrow keys still turn the view (vk_camera.cpp's
// `update_look`), which is a look and not one of the bindable actions.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/chunk_map.hpp"
#include "core/mob_hurt.hpp"
#include "engine/mobs/mob_target.hpp"
#include "engine/player_damage.hpp"
#include "ui/vitals_bar.hpp"
#include "engine/player_controller.hpp"
#include "src/client/render/vk_scene.hpp"

namespace vk1 {
class Window;
class ActionMap;
}

namespace vk1 {
namespace detail {

// The body the mob simulation notices, chases and hurts: `MobSim::drive` takes a
// `MobTarget*`, and this is the implementation the client hands it -- the same
// shape a remote body will answer later.
class PlayerBody : public VoxelEngine::MobTarget {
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

    // `/tp`: the body goes to `feet` with no velocity, and the point a death returns it
    // to stays where the run put it.
    void teleport(const farlands::Vec3& feet);

    // Fly mode: the body itself flies -- WASD on the yaw's ground axes, jump/sneak on
    // world Y, one normalised wish at `Camera::fly_speed` -- and the camera stays the
    // body's eye, so the look keeps working and stopping flight leaves the body where
    // it flew to. There is no free camera here: that rig is for a run with no body at
    // all (`--fly`).
    void set_fly(bool on) { fly_mode_ = on; }
    [[nodiscard]] bool fly_mode() const { return fly_mode_; }

    // One frame: build the input from the keyboard and this frame's yaw, tick the
    // body against the world, and write the interpolated eye into `camera`.
    // `speed_multiplier` is the shared move-speed multiplier, the knob a menu raises
    // and a slow field lowers; 1.0 is the ordinary walk.
    void step(const ActionMap& actions, float yaw, double delta, Camera& camera,
              VoxelEngine::CollisionResolver& resolver, float speed_multiplier = 1.0f);

    // The same step with the input given rather than read: what `--player-demo` uses
    // to walk and jump on its own. It is the same `PlayerSim` call underneath, so a
    // scripted run exercises the path a key press exercises.
    void step_with_input(const VoxelEngine::PlayerInput& input, double delta, Camera& camera,
                         VoxelEngine::CollisionResolver& resolver,
                         float speed_multiplier = 1.0f);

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
        // V1's own hand: a run respawns when this many sim ticks have passed after a
        // death, because a run has no death screen to press. -1 leaves the death for
        // the caller.
        int32_t respawn_after_ticks = -1;
        // The move-speed multiplier, passed straight to the sim; 1.0 leaves the
        // walk exactly as it was.
        float speed_multiplier = 1.0f;
        // A screen owns the input: the wish direction and every held flag stay at their
        // defaults while one is up, and the sim still ticks, so gravity and a jump
        // already in the air finish as they would with no screen.
        bool ui_open = false;
    };
    void drive(Window* window, ActionMap& actions, double now, double delta, Camera& camera,
               const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
               const DriveOptions& options);

    // One hit, through the shared damage chain (`engine/player_damage.hpp`) behind the body's own
    // hurt window (`core/mob_hurt.hpp`): the amount goes in as half-hearts, the window decides
    // whether it registers at all (inside the first half only a bigger hit, by its excess), the
    // reductions then run with the body's armor and no potion, and the answer is subtracted
    // from health. Returns what the health lost -- 0 for a refused hit.
    int32_t hurt(float half_hearts, VoxelEngine::DamageKind kind = VoxelEngine::DamageKind::Generic);

    // A mob's blow: the health chain above, and then the knockback away from `attacker`
    // when the hit really landed. A hit the hurt window refused moves the body nowhere,
    // and that is the gate's own answer, not a second test here.
    int32_t mob_hit(float half_hearts, const farlands::Vec3& attacker);

    // A body pressed against this one adds velocity: the player's half of the mutual
    // push-apart (`engine/entity_push.hpp`), through the sim's own `push`.
    void push(const farlands::Vec3& velocity) { sim_.push(velocity); }

    // Armor points worn, 0..20, capped. V1 has no worn armor yet, so a
    // run sets this by hand to show the reduction; the default is a bare body.
    void set_armor_points(float points) { armor_points_ = points; }
    [[nodiscard]] float armor_points() const { return armor_points_; }
    // Ticks left in the window and in the hurt's own animation window, for a probe.
    [[nodiscard]] int32_t hurt_resist_ticks() const { return window_.resist_ticks; }
    // The manual `hurt()` window and the sim's own (fall, drown, suffocation) are two
    // clocks; the HUD edge reads whichever is later, so a landing shows its red too.
    [[nodiscard]] int32_t hurt_anim_ticks() const {
        return sim_.get_hurt_anim_ticks() > window_.anim_ticks ? sim_.get_hurt_anim_ticks()
                                                               : window_.anim_ticks;
    }
    // The hit flash's 0..1 for a body drawn from outside: whichever of the two hurt
    // clocks is later, each read at the accumulator's fraction so the fade runs at
    // the render rate (`mob_hurt::flash_amount` is the window's own rule, and the
    // sim's interpolated clock the same one `hurt_lean_view` reads).
    [[nodiscard]] float hurt_flash_fraction() const {
        const float partial = sim_.get_accumulator_fraction();
        float fraction = VoxelEngine::mob_hurt::flash_amount(window_, partial);
        const float sim_ticks = sim_.get_render_hurt_anim_ticks(partial);
        const float sim_fraction =
            sim_ticks <= 0.0f
                ? 0.0f
                : (sim_ticks > static_cast<float>(VoxelEngine::kHurtAnimTime)
                       ? 1.0f
                       : sim_ticks / static_cast<float>(VoxelEngine::kHurtAnimTime));
        return sim_fraction > fraction ? sim_fraction : fraction;
    }

    // Half-hearts, and the breath in ticks (the sim's own clock). 0 health is a dead body: the
    // caller shows the death row and stops the input.
    [[nodiscard]] int32_t health() const { return health_; }
    [[nodiscard]] int32_t air_ticks() const { return sim_.get_air_ticks(); }
    [[nodiscard]] int32_t max_air() const { return VoxelEngine::PlayerSim::MAX_AIR; }
    [[nodiscard]] bool dead() const { return health_ <= 0; }

    // Respawn: health back to full, the body at the point it was put down at, its
    // velocity gone, and the hurt window shut -- a body that came back still holding
    // the window would refuse the first blow it took. The inventory is NOT touched: a
    // run keeps it on death, so there is nothing here to clear or to drop.
    void respawn();
    [[nodiscard]] int32_t respawns() const { return respawns_; }
    // Where a death sends the body back to: the feet `spawn`/`spawn_on_ground` chose.
    [[nodiscard]] farlands::Vec3 spawn_point() const { return spawn_point_; }

    // What the body was doing when the run ended. A screenshot cannot say whether it
    // was standing on the ground or falling through the sky, and "the physics match"
    // is exactly that question.
    void print_summary() const;

    // The world-space XZ direction the last step asked for, for a caller posing the body's
    // yaw from the same wish the sim moved by.
    [[nodiscard]] farlands::Vec3 move_direction() const { return last_wish_; }
    [[nodiscard]] farlands::Vec3 position() const { return sim_.get_position(); }
    // The tick and the tick's remainder the eye and the third-person body are drawn at: the
    // draw sits between the last two tick positions (`get_render_position(partial)`), not on
    // a raw tick.
    [[nodiscard]] farlands::Vec3 render_position() const {
        return sim_.get_render_position(sim_.get_accumulator_fraction());
    }
    [[nodiscard]] float tick_fraction() const { return sim_.get_accumulator_fraction(); }
    [[nodiscard]] farlands::Vec3 velocity() const { return sim_.get_velocity(); }
    [[nodiscard]] bool on_floor() const { return sim_.is_on_floor(); }
    [[nodiscard]] bool in_water() const { return sim_.is_in_water(); }
    [[nodiscard]] bool sneaking() const { return sim_.is_sneaking(); }
    [[nodiscard]] uint64_t ticks() const { return sim_.get_tick_count(); }
    // The state's name, for the run's own line: what the body believes it is doing
    // is the one thing a screenshot cannot show.
    [[nodiscard]] const char* state_name() const;

private:
    // One frame of `fly_mode_`: the wish, the teleport it does with it (`sim_.reset` puts
    // the body here), and the eye write every step ends with.
    void step_fly(const ActionMap& actions, float yaw, double delta, Camera& camera,
                  const DriveOptions& options);
    // The tail every step shares: the interpolated eye into the camera, and the hurt lean.
    void write_eye_camera(double delta, Camera& camera);
    // `sim_.reset` zeroes the sim's tick count, and the sim's own hurt window with it:
    // V1's mirror of that window has to be put back the
    // same way or its clock stays ahead of a count that started over -- which is what
    // left a respawned body refusing every blow but a bigger one, forever.
    void reset_sim(const farlands::Vec3& feet);

    VoxelEngine::PlayerSim sim_;
    bool spawned_ = false;
    bool spawned_reported_ = false;
    double demo_start_ = 0.0;
    uint64_t demo_printed_tick_ = 0;
    // Half-hearts left, at the vitals maximum at the start.
    int32_t health_ = farlands::ui::vitals::kMaxHealth;
    // The receiving side's clock (`core/mob_hurt.hpp`), ticked once per 20 Hz tick the sim runs.
    VoxelEngine::mob_hurt::Window window_{};
    float armor_points_ = 0.0f;
    // The last sim tick the window was ticked up to, so a frame worth three ticks ticks it three
    // times rather than once.
    uint64_t window_tick_ = 0;
    farlands::Vec3 spawn_point_{};
    int32_t respawns_ = 0;
    // How long the body has lain dead, in frames, for `DriveOptions::respawn_after_ticks`.
    int32_t dead_ticks_ = 0;
    farlands::Vec3 run_start_{};
    bool jump_started_ = false;
    float jump_start_y_ = 0.0f;
    float jump_peak_y_ = 0.0f;
    // The previous frame's jump flag, so the press edge (not the held state) queues a jump:
    // the sim latches a queued jump, and a tap shorter than one 50 ms tick still counts.
    bool jump_prev_ = false;
    // The wish the sim last moved by, world XZ.
    farlands::Vec3 last_wish_{};
    // The served eye height, eased toward the sim's target (`1 - 0.0001^delta`), so a
    // crouch changes the view smoothly.
    float rendered_eye_height_ = VoxelEngine::PlayerSim::STANDING_EYE;
    // The hit's lean, in the body's own frame: toward the attacker, or a side picked for a
    // hit with no attacker (a fall, a drown). `Camera::lean` is written from it each frame.
    farlands::Vec3 hurt_push_local_{};
    float hurt_side_ = 1.0f;
    bool fly_mode_ = false;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_PLAYER_HPP
