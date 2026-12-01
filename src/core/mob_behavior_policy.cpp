#include "core/mob_behavior.hpp"

#include <cstdint>

namespace VoxelEngine {

// The one decision function.
//
// Every branch below reads a flag or a threshold out of `profile`; none reads
// the body's name, so a new mob is a new combination of axes rather than a new
// branch here. The order is the order the goblin's own fight was written in, and
// it is the order a mob's decisions have to compose in:
//
//   1. territory, because a body out of its own place goes home rather than
//      fighting, whatever its disposition;
//   2. disposition, because a passive body has nothing to fight with;
//   3. the leash and the anger, which END a fight that has already started;
//   4. the run-away, which is the only rule a hurt body has;
//   5. the reach, which is where it swings;
//   6. the press, which is the last pace walked at a target no route reaches.
//
// Nothing here asks the world a question: `state.sees`, `state.wet` and
// `state.has_route` are what the caller already asked. That is what lets the
// same function run in the test binary, in a probe with a stub body, and in a
// body in a world, and answer the same thing in all three.
BehaviorAmbient BehaviorPolicy::idle(const BehaviorProfile& profile) noexcept {
    BehaviorAmbient ambient;
    ambient.wander = profile.lingers();
    ambient.loot = profile.loots();
    // A shout needs a pack: a solo body that "calls for help" is a body with
    // nobody to answer.
    ambient.shout = profile.call_for_help && profile.group != Grouping::Solo;
    return ambient;
}

BehaviorDecision BehaviorPolicy::decide(const BehaviorProfile& profile,
                                        const BehaviorState& state) noexcept {
    // The ambient half first, so a body's stroll, its loot errand and its shout
    // are answered by the same function whether it is deciding a fight or just
    // rolling an idle tick. The three bools are copied into the decision because
    // that is the one shape a caller of `decide` gets; the idle clock of a body
    // asks for `BehaviorAmbient` and pays for three bools, not fourteen fields.
    BehaviorDecision decision;
    decision.ambient = idle(profile);
    decision.flee_at = profile.flee_threshold(state.max_health);
    decision.leash = profile.leash_distance(state.follow_range);
    decision.suppressed = (profile.suppressed_by & state.suppressors) != 0;

    // What turns a disposition off, in the one place all four are answered: a
    // neutral body takes a target only once it has one (a hit, a shout), and a
    // conditional hostile loses it when a needs flag says so.
    switch (profile.disposition) {
        case Disposition::Passive:
            decision.may_target = false;
            break;
        case Disposition::Neutral:
            decision.may_target = profile.retaliate && (state.has_target || state.provoked);
            break;
        case Disposition::ConditionalHostile:
            decision.may_target = !decision.suppressed;
            break;
        case Disposition::Hostile:
            decision.may_target = true;
            break;
    }

    // 1. Territory. Outside its own radius the body goes home, and the target it
    //    had is dropped rather than followed out of its place.
    if (profile.territory != Territory::None && state.has_home) {
        decision.home = state.home_distance > profile.territory_radius();
    }
    if (decision.home) {
        decision.mode = BehaviorMode::Home;
        decision.give_up = state.has_target;
        return decision;
    }
    // 2. The run-away. It runs below its threshold whether or not it was already
    //    fighting -- a first tick at four health and twenty blocks is not a chase
    //    -- and it needs NO target: a passive body that was hit runs from where
    //    the hit came, which is the one rule a body with no anger to spend has.
    //    A body whose needs are met does not run from the body that met them, so
    //    suppression comes first: a fed wolf does not flee the feeder. And it
    //    never runs past its own distance: the fight ends once it has gone far
    //    enough rather than running for the rest of its life.
    if (profile.flee && !decision.suppressed &&
        (state.has_target || state.provoked) && state.health <= decision.flee_at) {
        if (state.away >= profile.flee_distance) {
            decision.give_up = true;
            decision.mode = BehaviorMode::Idle;
            return decision;
        }
        decision.flee = true;
        decision.mode = BehaviorMode::Flee;
        return decision;
    }
    // 3. Disposition. A suppressed body drops the fight it was in, which is what
    //    makes feeding a wolf END a chase instead of starting a quiet one.
    if (!decision.may_target) {
        decision.mode = BehaviorMode::Idle;
        decision.give_up = state.has_target;
        return decision;
    }
    // ...and a body with nothing to fight is idle: a pursue with no target is a
    // body that walks at nothing.
    if (!state.has_target) {
        decision.mode = BehaviorMode::Idle;
        return decision;
    }
    // 4. What ends a fight: the target's death, an anger window that ran out,
    //    and the distance past which a mob forgets what it was chasing.
    if (state.target_dead || state.anger_ticks <= 0 || state.gap > decision.leash) {
        decision.give_up = true;
        decision.mode = BehaviorMode::Idle;
        return decision;
    }
    // 5. The reach, with its slack on the way out: inside it, a body stops
    //    walking and swings, and it only walks again past the reach by the
    //    slack, so a boundary it hovers on does not flicker its route.
    decision.in_reach =
        state.gap <= profile.reach + (state.was_in_reach ? profile.reach_slack : 0.0f) &&
        state.sees;
    if (decision.in_reach) {
        decision.mode = BehaviorMode::Fight;
        decision.press = state.gap > profile.stop_distance;
        return decision;
    }
    // 6. The press. Liquid is a case a route cannot answer -- a goal anchors on
    //    dry ground, so a chase after a target in a pond resolves to the bank --
    //    so a wet body wades straight in. On dry land the same press is the last
    //    pace at a target that is in sight, close, and no higher than a step
    //    with no route in hand: the press never jumps.
    decision.press = state.wet || (state.sees && state.gap <= profile.close_gap &&
                                   !state.has_route && state.dy <= profile.press_rise);
    decision.mode = BehaviorMode::Pursue;
    return decision;
}

} // namespace VoxelEngine
