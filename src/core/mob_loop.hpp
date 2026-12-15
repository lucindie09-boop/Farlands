#ifndef FARLANDS_MOB_LOOP_HPP
#define FARLANDS_MOB_LOOP_HPP

// -----------------------------------------------------------------------------
// One mob's fight, tick by tick: the loop V1 runs so a body can notice, chase, hit,
// take damage, die and leave loot.
//
// Everything a decision reads is already the game's: `BehaviorPolicy::decide` answers
// the mode, `BehaviorProfile` holds the reach and the aggro range, `mob_pace` the pace,
// `MobAttributes` the health and the blow, and `LootRegistry` the loot table. What was
// missing is the ORDER -- a blow every `kAttackTicks`, a target that is given up, a body
// that dies once -- and that order lived in the Godot node (`goblin_think.cpp`), where a
// second client could not read it. It is here now, pure: no world, no scene, no RNG, so
// the test binary ticks it and the demo's two runs are the same run.
//
// A caller owns the world's questions: is the player in sight, what is the gap, is this
// body's feet on the ground. It builds a `BehaviorState` from them each tick; this file
// owns the blow's clock and the health.
//
// NOT here, and named so nobody thinks it was ported: the async route planner
// (`pathfinding/path_service.hpp`), and the mob's own model and pose. The receiver's hurt window
// and armor USED to be on this list; they are `core/mob_hurt.hpp`, and the port asks them in
// `vk_mob_fight.cpp::player_swing` before it hands the number here.
// -----------------------------------------------------------------------------

#include "core/mob_attributes.hpp"
#include "core/mob_behavior.hpp"

#include <cstdint>

namespace VoxelEngine {
namespace mob_loop {

// The game's decision layer ticks a mob at 20 Hz (`goblin_frame.cpp`), the same clock the
// bodies move on, so a blow's clock is in these ticks and not in frames.
inline constexpr int32_t kTickHz = 20;
inline constexpr double kTickSeconds = 1.0 / static_cast<double>(kTickHz);

// A blow every 20 ticks -- one a second (`godot_bindings/goblin_config.hpp`'s
// `kAttackTicks`, which `goblin_think.cpp` resets as it swings).
inline constexpr int32_t kAttackTicks = 20;

// The player's own swing: vanilla's 3-block punch reach and the bare hand's 1
// half-heart (`player_controller_internal.hpp`'s `kPunchReach` and `kBareHandDamage`).
// Named here because the interaction path is engine-free and may not include that
// header (it is a `godot::` one).
inline constexpr float kPunchReach = 3.0f;
inline constexpr float kBareHandDamage = 1.0f;

// The game's attack cadence while the button stays down: one swing every 10 ticks, 0.5 s at
// 20 tps (`godot_bindings/player_controller_internal.hpp`'s `kPunchInterval`). Named here for
// the same reason as the reach: the interaction path is engine-free and may not include that
// header.
inline constexpr float kPunchInterval = 0.5f;

// What a body carries between ticks. Its health is here and not in `BehaviorState`
// because a state is rebuilt each tick from the world and this is the body's own.
struct Fight {
    float health = 0.0f;      // half-hearts, from `MobAttributes::health` when it spawns
    int32_t attack_ticks = 0; // 0: the next blow inside reach lands this tick
    bool was_in_reach = false;
    bool dead = false;
};

// One tick's answer, in the caller's terms.
struct Step {
    BehaviorMode mode = BehaviorMode::Idle;
    bool chase = false;   // a wish toward the target
    bool press = false;   // straight at it: inside the close gap, the last pace before a blow
    bool flee = false;    // a wish away
    bool give_up = false; // the fight is over: dead target, anger out, past the leash
    bool hit = false;     // the blow this tick lands on the player
    float hit_damage = 0.0f; // half-hearts that blow costs
};

// One tick at 20 Hz. `state` is what the caller saw this tick -- the gap, the sight, the
// target's health -- with its question words filled from `fight` here, so a caller cannot
// forget to hand the body's own health to the policy.
Step step(const BehaviorProfile& profile, const MobAttributes& attributes,
          const BehaviorState& state, Fight& fight);

// The player's swing on a body, in half-hearts: the held item's own number, or the bare
// hand's when the item states none -- `engine/player_damage.hpp::swing_damage`'s rule, with
// the number the item tables hold. `held_block` is the inventory's selected id; a block, an
// item with no `attack_damage` and an unknown id all read as the bare hand's.
float player_swing_damage(int32_t held_block);

// What a swing takes off a body. This carries the number and subtracts it; the receiver's window
// and armor are its own caller's, and that rule IS `core/mob_hurt.hpp` (the Godot node's
// `goblin_body.cpp::take_damage`): `vk_mob_fight.cpp::player_swing` asks it, then provokes the
// body, then hands the cost here.
struct HitResult {
    float before = 0.0f;
    float after = 0.0f;
    bool died = false; // true on the hit that reaches 0, and never again
};
HitResult take_player_hit(Fight& fight, float half_hearts);

// The loot table a dead body rolls: the one named after the mob, which is the game's rule
// (`goblin_body.cpp::drop_loot` calls `LootTables::roll(mob_type_)`), not a name built here.
[[nodiscard]] const char* loot_table_for(const char* mob_name);

} // namespace mob_loop
} // namespace VoxelEngine

#endif // FARLANDS_MOB_LOOP_HPP
