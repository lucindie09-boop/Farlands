// The mob loop's order: see mob_loop.hpp for what is here and what is deliberately not.

#include "core/mob_loop.hpp"

#include "core/item_registry.hpp"
#include "engine/player_damage.hpp"

namespace VoxelEngine {
namespace mob_loop {

Step step(const BehaviorProfile& profile, const MobAttributes& attributes,
          const BehaviorState& state, Fight& fight) {
    Step out;
    // A dead body decides nothing and hits nothing: the caller removes it.
    if (fight.dead) return out;

    BehaviorState seen = state;
    seen.health = fight.health;
    seen.max_health = attributes.health;
    seen.was_in_reach = fight.was_in_reach;
    // The body's own reach numbers come from its entry, the way the Godot node hands its
    // own attributes in: a caller states what it can see, not what the file already says.
    seen.follow_range = attributes.follow_range;

    const BehaviorDecision decision = BehaviorPolicy::decide(profile, seen);
    out.mode = decision.mode;
    out.press = decision.press;
    out.chase = decision.mode == BehaviorMode::Pursue || decision.press;
    out.flee = decision.flee;
    out.give_up = decision.give_up;

    // The blow's clock runs every tick, the way `goblin_think.cpp` counts its
    // `attack_ticks_` down whether or not the target is still inside reach: a body that
    // steps out and back does not get a free blow for it.
    if (fight.attack_ticks > 0) {
        --fight.attack_ticks;
    }
    const bool may_swing = decision.in_reach && !decision.give_up && !decision.flee &&
                           !decision.suppressed;
    if (may_swing && fight.attack_ticks == 0) {
        fight.attack_ticks = kAttackTicks;
        out.hit = true;
        out.hit_damage = attributes.damage;
    }
    fight.was_in_reach = decision.in_reach;
    return out;
}

float player_swing_damage(int32_t held_block) {
    // The same lookup the game's `try_punch` makes, then the same floor: an item that
    // states no damage is a fist, never a swing worth nothing.
    const float item_damage = VoxelEngine::ItemRegistry::get_instance().get_item_attack_damage(
        static_cast<BlockID>(held_block));
    return swing_damage(item_damage, kBareHandDamage);
}

HitResult take_player_hit(Fight& fight, float half_hearts) {
    HitResult result;
    result.before = fight.health;
    if (fight.dead || half_hearts <= 0.0f) {
        result.after = fight.health;
        return result;
    }
    fight.health -= half_hearts;
    if (fight.health < 0.0f) fight.health = 0.0f;
    result.after = fight.health;
    if (fight.health <= 0.0f) {
        fight.dead = true;
        result.died = true;
    }
    return result;
}

const char* loot_table_for(const char* mob_name) { return mob_name; }

} // namespace mob_loop
} // namespace VoxelEngine
