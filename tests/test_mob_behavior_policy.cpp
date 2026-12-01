#include "doctest.h"

#include "core/mob_behavior.hpp"

using namespace VoxelEngine;

// The policy, on its own: no world, no scene, no RNG and no mob name. These are
// the six behaviour cases, each a profile and a state the caller would have asked
// the world for, and each is the answer the same function gives a body in a real
// world -- because the world's answers arrive in the state and nothing else does.
namespace {

BehaviorProfile goblin() {
    BehaviorProfile profile;
    profile.name = "goblin";
    return profile;  // every field the struct's default: the goblin's numbers
}

BehaviorProfile neutral() {
    BehaviorProfile profile = goblin();
    profile.disposition = Disposition::Neutral;
    return profile;
}

BehaviorProfile wolf() {
    BehaviorProfile profile = goblin();
    profile.disposition = Disposition::ConditionalHostile;
    profile.group = Grouping::Pack;
    profile.suppressed_by = static_cast<uint8_t>(static_cast<uint8_t>(Suppressor::Fed) |
                                                static_cast<uint8_t>(Suppressor::Tamed));
    profile.flee_form = kFleeFraction;
    profile.flee_fraction = 0.2f;
    return profile;
}

BehaviorProfile deer() {
    BehaviorProfile profile = goblin();
    profile.disposition = Disposition::Passive;
    profile.retaliate = false;
    profile.flee_form = kFleeFraction;
    profile.flee_fraction = 0.6f;
    return profile;
}

BehaviorProfile guard() {
    BehaviorProfile profile = goblin();
    profile.disposition = Disposition::Neutral;
    profile.territory = Territory::GuardPost;
    profile.guard_radius = 8.0f;
    return profile;
}

// A body that has taken a target and can see it, `gap` blocks away, at full health.
BehaviorState engaged(float gap, float health = 12.0f) {
    BehaviorState state;
    state.health = health;
    state.max_health = 12.0f;
    state.follow_range = 35.0f;
    state.has_target = true;
    state.sees = true;
    state.gap = gap;
    state.away = gap;
    state.anger_ticks = 400;
    return state;
}

} // namespace

TEST_CASE("always hostile: it takes a target, pursues it, and gives up outside its leash") {
    const BehaviorProfile profile = goblin();
    const BehaviorDecision far = BehaviorPolicy::decide(profile, engaged(5.0f));
    CHECK(far.may_target);
    CHECK_FALSE(far.give_up);
    CHECK_FALSE(far.flee);
    CHECK_FALSE(far.in_reach);
    CHECK(far.mode == BehaviorMode::Pursue);
    // Five blocks, in sight, no route, inside the profile's close gap: the last
    // pace is walked straight at it. Past that gap it walks the route instead.
    CHECK_FALSE(far.press);

    const BehaviorDecision close = BehaviorPolicy::decide(profile, engaged(3.0f));
    CHECK(close.mode == BehaviorMode::Pursue);
    CHECK(close.press);

    // The reach, with the slack on the way out only: 1.6 is outside 1.45 until it
    // was already inside, which is what stops a boundary flickering.
    BehaviorState near = engaged(1.4f);
    const BehaviorDecision hit = BehaviorPolicy::decide(profile, near);
    CHECK(hit.in_reach);
    CHECK(hit.mode == BehaviorMode::Fight);
    near.gap = 1.6f;
    CHECK_FALSE(BehaviorPolicy::decide(profile, near).in_reach);
    near.was_in_reach = true;
    CHECK(BehaviorPolicy::decide(profile, near).in_reach);

    // ...and the leash is the policy's own: it is the body's follow range when the
    // profile states none, which is the goblin's 35 from data/mobs.json.
    const BehaviorDecision past = BehaviorPolicy::decide(profile, engaged(36.0f));
    CHECK(past.give_up);
    CHECK(past.mode == BehaviorMode::Idle);
    BehaviorState lured = engaged(36.0f);
    BehaviorProfile short_leash = goblin();
    short_leash.leash = 20.0f;
    CHECK(BehaviorPolicy::decide(short_leash, lured).give_up);
    lured.gap = 15.0f;
    lured.away = 15.0f;
    CHECK_FALSE(BehaviorPolicy::decide(short_leash, lured).give_up);
}

TEST_CASE("neutral: it ignores everything until it is attacked, and disengages after") {
    const BehaviorProfile profile = neutral();
    BehaviorState idle;
    idle.health = 12.0f;
    idle.max_health = 12.0f;
    idle.follow_range = 35.0f;
    const BehaviorDecision ignored = BehaviorPolicy::decide(profile, idle);
    CHECK_FALSE(ignored.may_target);
    CHECK(ignored.mode == BehaviorMode::Idle);

    // The tick a hit lands, it answers: the caller has taken the target by now, so
    // `has_target` is what the policy reads.
    BehaviorState hit = idle;
    hit.provoked = true;
    CHECK(BehaviorPolicy::decide(profile, hit).may_target);
    BehaviorState fighting = engaged(1.0f);
    const BehaviorDecision answer = BehaviorPolicy::decide(profile, fighting);
    CHECK(answer.may_target);
    CHECK(answer.in_reach);

    // ...and it disengages when the anger runs out, with no oscillation back.
    fighting.anger_ticks = 0;
    const BehaviorDecision over = BehaviorPolicy::decide(profile, fighting);
    CHECK(over.give_up);
    CHECK_FALSE(over.in_reach);
    // A neutral that never retaliates is a passive body with a different name.
    BehaviorProfile shy = neutral();
    shy.retaliate = false;
    CHECK_FALSE(BehaviorPolicy::decide(shy, engaged(2.0f)).may_target);
}

TEST_CASE("conditional hostile: hostile by default, and fed or tamed ends it") {
    const BehaviorProfile profile = wolf();
    const BehaviorDecision hostile = BehaviorPolicy::decide(profile, engaged(1.0f))
;
    CHECK(hostile.may_target);
    CHECK_FALSE(hostile.suppressed);
    CHECK(hostile.in_reach);

    BehaviorState fed = engaged(2.0f);
    fed.suppressors = static_cast<uint8_t>(Suppressor::Fed);
    const BehaviorDecision stopped = BehaviorPolicy::decide(profile, fed);
    CHECK(stopped.suppressed);
    CHECK_FALSE(stopped.may_target);
    CHECK(stopped.give_up);
    // Tamed does the same, and a body with neither flag is hostile again, which
    // is what makes the suppression a flag rather than a state machine.
    BehaviorState tamed = engaged(2.0f);
    tamed.suppressors = static_cast<uint8_t>(Suppressor::Tamed);
    CHECK_FALSE(BehaviorPolicy::decide(profile, tamed).may_target);
    CHECK(BehaviorPolicy::decide(profile, engaged(2.0f)).may_target);
    // A fed body with nothing to fight is idle and never takes a target, so a
    // fed wolf in a herd of sheep is not a fight waiting to happen.
    BehaviorState quiet;
    quiet.health = 20.0f;
    quiet.max_health = 20.0f;
    quiet.suppressors = static_cast<uint8_t>(Suppressor::Fed);
    const BehaviorDecision calm = BehaviorPolicy::decide(profile, quiet);
    CHECK_FALSE(calm.may_target);
    CHECK_FALSE(calm.give_up);
}

TEST_CASE("flee: it leaves below its threshold, recovers, and can re-enter") {
    const BehaviorProfile profile = deer();
    // A deer at 60% of twelve is a deer at 7.2 half-hearts: below it, it runs.
    const BehaviorDecision run = BehaviorPolicy::decide(profile, engaged(3.0f, 7.0f));
    CHECK(run.flee);
    CHECK(run.mode == BehaviorMode::Flee);
    CHECK_FALSE(run.may_target);  // it never took the target in the first place
    const BehaviorDecision stays = BehaviorPolicy::decide(profile, engaged(3.0f, 8.0f));
    CHECK_FALSE(stays.flee);

    // A run-away that has gone far enough ends the fight rather than running
    // forever: past `flee_distance` there is nothing left to run from.
    BehaviorState far = engaged(3.0f, 2.0f);
    far.away = 30.0f;
    CHECK(BehaviorPolicy::decide(profile, far).give_up);
    // ...and the re-entry is the same function: a body that is no longer below its
    // threshold is no longer running, which is what a flag clears.
    BehaviorState healed = engaged(3.0f, 11.0f);
    healed.was_in_reach = false;
    const BehaviorDecision again = BehaviorPolicy::decide(profile, healed);
    CHECK_FALSE(again.flee);

    // A profile whose run-away is off never runs, whatever its health.
    BehaviorProfile brave = goblin();
    brave.flee = false;
    const BehaviorDecision stands = BehaviorPolicy::decide(brave, engaged(1.0f, 1.0f));
    CHECK_FALSE(stands.flee);
    CHECK(stands.in_reach);
}

TEST_CASE("territorial: it engages inside its radius and returns outside it") {
    const BehaviorProfile profile = guard();
    BehaviorState inside = engaged(1.0f);
    inside.has_home = true;
    inside.home_distance = 3.0f;
    const BehaviorDecision fights = BehaviorPolicy::decide(profile, inside);
    CHECK(fights.in_reach);
    CHECK_FALSE(fights.home);
    CHECK_FALSE(fights.give_up);

    BehaviorState out = engaged(20.0f);
    out.has_home = true;
    out.home_distance = 40.0f;
    const BehaviorDecision returns = BehaviorPolicy::decide(profile, out);
    CHECK(returns.home);
    CHECK(returns.mode == BehaviorMode::Home);
    CHECK(returns.give_up);  // the target it had is dropped, not followed
    CHECK_FALSE(returns.in_reach);
    // A body with no home is not territorial, so the axis is inert until a caller
    // gives it a place -- which is what makes the guard a profile and not a class.
    BehaviorState homeless = engaged(20.0f);
    CHECK_FALSE(BehaviorPolicy::decide(profile, homeless).home);
    // An out-of-radius body with nothing to fight still goes home.
    BehaviorState quiet = out;
    quiet.has_target = false;
    const BehaviorDecision walk = BehaviorPolicy::decide(profile, quiet);
    CHECK(walk.home);
    CHECK_FALSE(walk.give_up);
}

TEST_CASE("a transition never oscillates, parks a targeting body, or keeps a dead target") {
    // A passive body: every state answers the same thing, so there is nothing to
    // oscillate between -- and the target it was given is dropped once.
    const BehaviorProfile passive = deer();
    CHECK_FALSE(BehaviorPolicy::decide(passive, engaged(2.0f)).may_target);
    CHECK(BehaviorPolicy::decide(passive, engaged(2.0f)).give_up);
    BehaviorState parked;
    parked.health = 12.0f;
    parked.max_health = 12.0f;
    CHECK_FALSE(BehaviorPolicy::decide(passive, parked).may_target);
    CHECK_FALSE(BehaviorPolicy::decide(passive, parked).give_up);

    // A dead target, a sleeping body and a body whose target is gone all have to
    // read as "no fight": none of them may answer a reach or a press.
    BehaviorState dead = engaged(1.0f);
    dead.target_dead = true;
    const BehaviorDecision gone = BehaviorPolicy::decide(goblin(), dead);
    CHECK(gone.give_up);
    CHECK_FALSE(gone.in_reach);
    CHECK_FALSE(gone.press);

    // A fed wolf stays fed across every state: no tick in the sequence answers a
    // target, so feeding cannot be undone by a decision.
    for (int32_t anger = 400; anger >= 0; anger -= 100) {
        BehaviorState fed = engaged(2.0f);
        fed.suppressors = static_cast<uint8_t>(Suppressor::Fed);
        fed.anger_ticks = anger;
        CHECK_FALSE(BehaviorPolicy::decide(wolf(), fed).may_target);
    }

    // The same inputs always answer the same thing: the policy is a function of
    // the profile and the state and nothing else, which is what makes an AI trace
    // reproducible.
    const BehaviorDecision first = BehaviorPolicy::decide(wolf(), engaged(3.0f, 3.0f));
    const BehaviorDecision second = BehaviorPolicy::decide(wolf(), engaged(3.0f, 3.0f));
    CHECK(first.mode == second.mode);
    CHECK(first.flee == second.flee);
    CHECK(first.give_up == second.give_up);
    CHECK(first.flee_at == doctest::Approx(second.flee_at));
}

TEST_CASE("the activity mask is what makes a pursuer a pursuer and a looter a looter") {
    BehaviorProfile zombie = goblin();
    zombie.activity = static_cast<uint8_t>(Activity::Pursuit);
    const BehaviorDecision hunt = BehaviorPolicy::decide(zombie, engaged(4.0f));
    CHECK(hunt.may_target);
    CHECK(hunt.mode == BehaviorMode::Pursue);
    CHECK_FALSE(hunt.ambient.wander);  // it never strolls
    CHECK_FALSE(hunt.ambient.loot);    // ...and it never picks anything up
    // The goblin has all three, which is the same policy with a different mask.
    const BehaviorDecision gather = BehaviorPolicy::decide(goblin(), engaged(4.0f));
    CHECK(gather.ambient.wander);
    CHECK(gather.ambient.loot);
    // A shout needs a pack: a solo body that "calls for help" has nobody to call.
    BehaviorProfile alone = goblin();
    alone.call_for_help = true;
    alone.group = Grouping::Solo;
    CHECK_FALSE(BehaviorPolicy::decide(alone, engaged(4.0f)).ambient.shout);
    CHECK(BehaviorPolicy::decide(goblin(), engaged(4.0f)).ambient.shout);
}

// The three ambient verbs have ONE owner. `idle` is the answer the body asks for
// before it rolls a stroll, scans for a pile or shouts for its pack, and `decide`
// starts from the same call -- so a rule changed in one place is a rule changed
// for both, and the body cannot drift from the policy it carries.
TEST_CASE("the ambient verbs are the policy's, and decide starts from the same call") {
    const BehaviorProfile pack = goblin();
    const BehaviorAmbient ambient = BehaviorPolicy::idle(pack);
    CHECK(ambient.wander);
    CHECK(ambient.loot);
    CHECK(ambient.shout);
    const BehaviorDecision decided = BehaviorPolicy::decide(pack, engaged(4.0f));
    CHECK(decided.ambient.wander == ambient.wander);
    CHECK(decided.ambient.loot == ambient.loot);
    CHECK(decided.ambient.shout == ambient.shout);
    // A pursuer with no ambient half: the same call answers false, which is the
    // stroll the body's idle clock never rolls and the pile it never scans.
    BehaviorProfile zombie = goblin();
    zombie.activity = static_cast<uint8_t>(Activity::Pursuit);
    CHECK_FALSE(BehaviorPolicy::idle(zombie).wander);
    CHECK_FALSE(BehaviorPolicy::idle(zombie).loot);
    BehaviorProfile alone = goblin();
    alone.group = Grouping::Solo;
    CHECK_FALSE(BehaviorPolicy::idle(alone).shout);
    // Movement is a CAPABILITY, not an ambient verb: a stationary body has the
    // same idle answer as a walking one, and does not walk.
    BehaviorProfile stone = goblin();
    stone.movement = Movement::Stationary;
    CHECK_FALSE(stone.moves());
    CHECK(BehaviorPolicy::idle(stone).wander == ambient.wander);
    CHECK(BehaviorPolicy::idle(stone).shout == ambient.shout);
    // Every shape of the axes, not only the goblin: the body's answer is the same call
    // `decide` starts from, so no profile can make the two disagree.
    BehaviorProfile herd = goblin();
    herd.disposition = Disposition::Passive;
    herd.group = Grouping::Herd;
    BehaviorProfile swarm = goblin();
    swarm.disposition = Disposition::Passive;
    swarm.group = Grouping::Swarm;
    swarm.movement = Movement::Flying;
    swarm.call_for_help = false;
    BehaviorProfile looter = goblin();
    looter.activity = static_cast<uint8_t>(Activity::Loot);
    const BehaviorProfile* const shapes[] = {&pack, &zombie, &alone, &stone, &herd,  &swarm,
                                             &looter};
    for (const BehaviorProfile* profile : shapes) {
        const BehaviorDecision decided_here = BehaviorPolicy::decide(*profile, engaged(4.0f));
        const BehaviorAmbient ambient_here = BehaviorPolicy::idle(*profile);
        CHECK(decided_here.ambient.wander == ambient_here.wander);
        CHECK(decided_here.ambient.loot == ambient_here.loot);
        CHECK(decided_here.ambient.shout == ambient_here.shout);
    }
}
