#ifndef FARLANDS_PLAYER_CONTROLLER_HPP
#define FARLANDS_PLAYER_CONTROLLER_HPP

#include <algorithm>
#include <cstdint>
#include <vector>

#include "core/base_types.hpp"
#include "engine/player_damage.hpp"

namespace VoxelEngine {

class CollisionResolver;

enum class MoveState : uint8_t {
    WALKING,
    SPRINTING,
    SNEAKING,
    AIRBORNE
};

struct PlayerInput {
    farlands::Vec3 wish_direction;  // camera-relative, XZ-normalized
    bool jump_pressed = false;
    bool sprint_held = false;
    bool sneak_held = false;
    bool move_forward_held = false;
    float yaw = 0.0f;  // facing angle for sprint-jump boost
};

// What the hits resolved since the last drain did, in half-hearts. The node
// turns `health_delta` into a health change, `amount` into the size of the hit
// for feedback (it survives absorption, so a hit fully soaked by the yellow
// buffer still reports its weight), and `hurt` into the visible hurt response.
// All three are zero on a frame with no damage, so a caller can act every frame
// unconditionally.
//
// `by_attacker` and `attacker_position` describe the hit that produced `hurt`,
// for the visible lean: an attacker-caused hit leans the view back toward the
// attacker, while an environmental one has no bearing of its own and rolls the
// view instead. They are copied only from a hit that actually registered, so a
// resisted repeat leaves the previous values alone.
struct DamageEvents {
    float health_delta = 0.0f;
    float amount = 0.0f;
    bool hurt = false;
    bool by_attacker = false;
    farlands::Vec3 attacker_position;
};

class PlayerSim {
public:
    // Vanilla constants — all blocks/tick unless noted
    static constexpr float TICK_RATE = 20.0f;
    static constexpr float TICK_DT = 1.0f / 20.0f;
    static constexpr float GRAVITY = 0.08f;
    static constexpr float VERTICAL_DRAG = 0.98f;
    static constexpr float AIR_FRICTION = 0.91f;
    static constexpr float DEFAULT_SLIPPERINESS = 0.6f;
    static constexpr float GROUND_ACCEL = 0.1f;
    static constexpr float AIR_ACCEL = 0.02f;
    static constexpr float JUMP_VELOCITY = 0.42f;
    static constexpr float SPRINT_JUMP_BOOST = 0.2f;
    static constexpr float STEP_HEIGHT = 0.6f;

    // --- Liquid movement (a body sinks slowly and swims up) ---
    // A liquid is swum through rather than stood on, so these replace the
    // airborne numbers while the feet are inside a liquid cell. Tuned to the
    // reference feel: sinking about 1.6 blocks/s, moving at ~1/5 land speed,
    // and rising while jump is held. Without them a body falls through water at
    // full speed and walks on the bottom, i.e. water reads as air.
    static constexpr float WATER_SINK = 0.02f;        // downward pull per tick (vs GRAVITY 0.08)
    static constexpr float WATER_DRAG = 0.8f;         // per-tick retention (vs VERTICAL_DRAG 0.98 air, 0.91 ground)
    static constexpr float WATER_ACCEL = 0.02f;       // horizontal acceleration (vs GROUND_ACCEL 0.1)
    static constexpr float WATER_RISE = 0.04f;        // upward impulse per tick while jump is held
    static constexpr float WATER_LEDGE_BOOST = 0.3f;  // upward kick when swimming into a wall
    // Vanilla fall damage: landings further than 3 blocks hurt, 1 half-heart
    // per extra block (floor(fall_distance - 3)).
    static constexpr float SAFE_FALL_DISTANCE = 3.0f;
    // Air: 15 s of breath (300 ticks) before drowning, refilled at 4 ticks per
    // tick once the eye is clear. A drowned or suffocated hit is one source among
    // the others, so the hurt window paces the repeats rather than a timer here.
    static constexpr int MAX_AIR = 300;
    static constexpr int AIR_REFILL_PER_TICK = 4;
    static constexpr float DROWN_DAMAGE = 2.0f;      // half-hearts per drowned hit
    static constexpr float SUFFOCATE_DAMAGE = 1.0f;  // half-hearts per suffocated hit
    // Receiving knockback (blocks/tick): the same 0.4 base the reference uses
    // and the combat dummy mirrors, so a hit shoves either body identically.
    static constexpr float KNOCKBACK_SPEED = 0.4f;
    static constexpr float WALK_MULT = 1.0f;
    static constexpr float SPRINT_MULT = 1.3f;
    static constexpr float SNEAK_MULT = 0.3f;

    // Hitboxes. `static const` rather than `constexpr` because the class declares them here
    // and defines them in the .cpp, where the reference's own values are written down once.
    static const farlands::Vec3 STANDING_SIZE;
    static const farlands::Vec3 SNEAKING_SIZE;
    static constexpr float STANDING_EYE = 1.62f;
    static constexpr float SNEAKING_EYE = 1.27f;

    // The box THIS body is solved as, and the eye inside it. A player keeps the reference's
    // 0.6 x 1.8 with the 1.62 eye; a mob is not a player's height and sets its own from its data
    // (`data/mobs.json` "height"), the footprint and the eye's place below the top of the head
    // holding. Every read of the box inside a tick goes through `body_size()`, so there is one
    // answer and no site that forgot the mob.
    void set_body_height(float blocks);
    [[nodiscard]] float get_body_height() const {
        return body_height_ > 0.0f ? body_height_ : STANDING_SIZE.y;
    }
    [[nodiscard]] farlands::Vec3 body_size() const;

    void reset(const farlands::Vec3& initial_pos);
    void accumulate_and_tick(double frame_delta, const PlayerInput& input,
                             CollisionResolver& cr, float step_height = STEP_HEIGHT,
                             float speed_multiplier = 1.0f);

    float get_accumulator_fraction() const;
    // Where inside a tick this body starts, as a fraction of TICK_DT in [0, 1). Bodies spawned
    // on one frame otherwise all tick on the same physics frame. `reset` zeroes it.
    void set_tick_phase(float fraction) {
        accumulator_ = std::clamp(fraction, 0.0f, 0.999f) * TICK_DT;
    }
    farlands::Vec3 get_render_position(float partial_tick) const;
    farlands::Vec3 get_camera_position(float partial_tick) const;
    // The visible hurt, sampled between sim ticks for the render rate. The clock
    // falls one per tick, so it is sampled forward to the next tick: full the
    // instant the hit lands, then falling immediately with no fixed-step lag.
    float get_render_hurt_anim_ticks(float partial_tick) const;
    // Freezes the interpolated view exactly on position_ — used on death, so
    // the camera lands where the body did instead of mid-lerp above it.
    void snap_render_position() { prev_position_ = position_; }
    MoveState get_state() const { return state_; }
    bool is_on_floor() const { return on_floor_; }
    // True when this tick's feet are inside a liquid cell.
    bool is_in_water() const { return in_water_; }
    // Sneaking is the same test the movement multiplier uses -- a sneak input
    // held with the feet on the floor -- so the body's pose cannot disagree with
    // the speed the sim actually moved at.
    bool is_sneaking() const { return sneaking_; }
    // The sprint state machine's own flag: sticky while forward is held, cleared
    // by letting go or by hitting a wall, and one tick stale while airborne.
    bool is_sprinting() const { return sprint_active_; }
    float get_eye_height() const;
    farlands::Vec3 get_velocity() const { return velocity_; }
    farlands::Vec3 get_position() const { return position_; }
    float get_fall_distance() const { return fall_distance_; }
    // Per-body fall numbers: how far this body may drop before a landing hurts, and what
    // that landing costs relative to the reference's one half-heart a block. A mob sets
    // them from its data; the player sets none and keeps SAFE_FALL_DISTANCE above.
    void set_safe_fall_distance(float blocks) { safe_fall_distance_ = blocks; }
    float get_safe_fall_distance() const { return safe_fall_distance_; }
    void set_fall_damage_multiplier(float multiplier) { fall_damage_multiplier_ = multiplier; }
    float get_fall_damage_multiplier() const { return fall_damage_multiplier_; }
    // How much of a shove's HORIZONTAL push this body's own weight shrugs off, 0..1 (1 is
    // none of it). The vertical hop is not reduced: a heavy body still leaves the ground.
    void set_knockback_resistance(float resistance) { knockback_resistance_ = resistance; }
    float get_knockback_resistance() const { return knockback_resistance_; }
    // Half-hearts queued by landings since the last call; consuming clears it.
    int consume_pending_fall_damage();

    // --- Receiving combat (see engine/player_damage.hpp) ---
    // Queue one hit. It is resolved at the end of a tick, so a caller can queue
    // from outside the tick (an input handler, later an entity) and every source
    // is judged against the same window state in a defined order. Calling it
    // more than once is fine; the sources are resolved in the order queued.
    void queue_damage(const DamageSource& source);
    // Everything the resolved hits have done since the last call: health to
    // remove this frame and whether any hit produced feedback. Consuming clears
    // the accumulators.
    DamageEvents consume_damage_events();
    // The defensive snapshot the reductions read (armor, effects, blocking,
    // difficulty). Absorption is NOT here because damage spends it; see below.
    void set_damage_inputs(const DamageInputs& inputs) { damage_inputs_ = inputs; }
    const DamageInputs& get_damage_inputs() const { return damage_inputs_; }
    // The yellow-heart buffer, in half-hearts. Spent before health by a hit.
    void set_absorption(float half_hearts) { absorption_ = half_hearts; }
    float get_absorption() const { return absorption_; }
    // Ticks left in each window: the resistance window gates repeats, the anim
    // window drives the visible hurt. Exposed for tests and HUD-adjacent code.
    int get_hurt_resist_ticks() const { return hurt_resist_ticks_; }
    int get_hurt_anim_ticks() const { return hurt_anim_ticks_; }

    // Remaining breath in ticks (0..MAX_AIR), for the bubble HUD. 0 means the
    // eye has been under a liquid long enough that drowning is now ticking.
    int get_air_ticks() const { return air_ticks_; }
    // The breath, set from outside: a respawn, a load, or a probe that needs to see the row.
    void set_air_ticks(int ticks) { air_ticks_ = std::clamp(ticks, 0, MAX_AIR); }

    void queue_jump() { jump_queued_ = true; }

    // A shove from outside the damage queue, for a victim that keeps its own health: the
    // reference's base knockback and the same hurt window a queued hit opens, so one
    // gate paces both the shove and the caller's damage. False while the window resists
    // the hit, in which case nothing moves at all.
    bool shove(const farlands::Vec3& attacker_position,
               const farlands::Vec3& extra_velocity = farlands::Vec3());

    // Add velocity, the way the reference's `Entity::push` does: the ENTITY half of a body's
    // motion, which is what push-apart between two bodies applies (src/engine/entity_push.hpp).
    // Nothing here touches the hurt state or the hurt window -- being leaned on is not a blow.
    void push(const farlands::Vec3& velocity);

    // Sim ticks taken since reset. A caller driving the body at the frame rate (an
    // entity deciding on a route) can measure its own timers in the ticks the body
    // actually took rather than in frames, which are not the same rate.
    uint64_t get_tick_count() const { return tick_count_; }

private:
    void tick(const PlayerInput& input, CollisionResolver& cr, float step_height, float speed_multiplier);
    // Resolve every queued source against the hurt window and accumulate what it
    // did. Called at the end of a tick, after that tick's fall damage (if any)
    // has been queued, so a landing hurts on the tick it happens.
    void resolve_incoming_damage();
    // Shove the body on a registered full hit: halve the current velocity on
    // every axis, add `direction`'s horizontal knockback and the vertical one
    // capped at the base speed -- the reference's base knockback, and the same
    // one dummy.gd applies. The caller has already decided the hit registers, so
    // this is unconditional. Only an attacker hit calls it, with the direction
    // away from the attacker; natural damage (a landing, a drown, a cactus, fire)
    // has no attacker to be shoved away from and does not shove at all.
    void apply_knockback(const farlands::Vec3& direction);
    // Queue this tick's environmental sources: drowning once the breath is gone
    // with the eye under a liquid, suffocation with the head inside a full solid,
    // and contact damage for a body touching a block that deals it (cactus). They
    // enter the same queue as everything else, so the hurt window paces the
    // repeats and the reductions can soften them. Called at the end of a tick,
    // after the move, right before the queue is resolved.
    void apply_environmental_hazards(CollisionResolver& cr);

    farlands::Vec3 position_;
    farlands::Vec3 prev_position_;
    farlands::Vec3 velocity_;
    MoveState state_ = MoveState::AIRBORNE;
    bool on_floor_ = false;
    bool in_water_ = false;
    bool sneaking_ = false;
    bool jump_queued_ = false;
    bool sprint_active_ = false;
    bool prev_sprint_active_ = false;
    float accumulator_ = 0.0f;
    uint64_t tick_count_ = 0;
    float fall_distance_ = 0.0f;
    // The fall and shove numbers a body's own data may move. Left at the player's own, so
    // a body that sets none of them moves and hurts exactly as it did before they existed.
    float safe_fall_distance_ = SAFE_FALL_DISTANCE;
    float fall_damage_multiplier_ = 1.0f;
    float knockback_resistance_ = 0.0f;
    // 0 means "the reference's own box": a body that sets no height is solved exactly as a
    // player is, which is what the player itself keeps and what a stale DLL's mob keeps too.
    float body_height_ = 0.0f;
    int pending_fall_damage_ = 0;
    int air_ticks_ = MAX_AIR;         // remaining breath, in ticks

    // Receiving-combat state. The `incoming_damage_` queue is drained every
    // tick, so it never grows without bound even if a caller keeps queueing.
    std::vector<DamageSource> incoming_damage_;
    DamageInputs damage_inputs_;      // armor/effects/blocking/difficulty
    float absorption_ = 0.0f;         // yellow-heart buffer, in half-hearts
    int hurt_resist_ticks_ = 0;       // 0..kHurtResistTime
    int hurt_anim_ticks_ = 0;         // 0..kHurtAnimTime
    float last_damage_ = 0.0f;        // the difficulty-scaled amount of the last registered hit
    float pending_health_damage_ = 0.0f;  // this frame's health damage, all sources
    float pending_hit_amount_ = 0.0f;     // this frame's hit size for feedback, all sources
    bool pending_hurt_ = false;       // a full hit registered this frame
    bool pending_hit_by_attacker_ = false;   // ...and whether an attacker caused it
    farlands::Vec3 pending_hit_attacker_;    // ...and where that attacker was
};

} // namespace VoxelEngine
#endif
