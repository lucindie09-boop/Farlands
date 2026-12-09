// The mob loop: the blow's clock, the death, and the fact that two runs of one input are
// one run. See src/core/mob_loop.hpp.

#include "doctest.h"

#include <string>
#include <vector>

#include "core/mob_loop.hpp"

using namespace VoxelEngine;
using namespace VoxelEngine::mob_loop;

namespace {

// A goblin: the shipped numbers, without a registry read, so a test states what it means.
MobAttributes goblin() {
    MobAttributes attributes;
    attributes.name = "goblin";
    attributes.health = 12.0f;
    attributes.damage = 2.0f;
    attributes.speed = 0.30f;
    attributes.height = 1.4375f;
    attributes.follow_range = 35.0f;
    attributes.alert_box = 32.0f;
    return attributes;
}

// The profile a goblin runs: hostile, hunting, on the ground, in a pack.
BehaviorProfile profile() {
    BehaviorProfile chosen;
    chosen.name = "goblin_pack";
    chosen.disposition = Disposition::Hostile;
    chosen.movement = Movement::Ground;
    chosen.hunts = true;
    chosen.flee = true;
    chosen.flee_health = 4.0f;
    chosen.reach = 1.45f;
    chosen.reach_slack = 0.5f;
    chosen.stop_distance = 0.9f;
    chosen.close_gap = 4.0f;
    chosen.aggro_range = 16.0f;
    return chosen;
}

// A target standing `gap` blocks away, in sight, with the anger window still running: the
// policy ends a fight whose anger ran out, so a state with none is a body that has given up.
BehaviorState target_at(float gap, bool sees = true) {
    BehaviorState state;
    state.has_target = true;
    state.sees = sees;
    state.gap = gap;
    state.away = gap;
    state.dy = 0.0f;
    state.anger_ticks = 400;
    state.follow_range = 35.0f;
    return state;
}

} // namespace

TEST_CASE("Mob loop: a blow lands once a second, not once a tick") {
    const MobAttributes attributes = goblin();
    const BehaviorProfile run = profile();
    Fight fight{attributes.health};

    std::vector<int32_t> blows;
    for (int32_t tick = 0; tick < 45; ++tick) {
        const Step step_now = step(run, attributes, target_at(1.0f), fight);
        if (step_now.hit) {
            blows.push_back(tick);
            // The blow is the data's own number: mobs.json's `damage`, in half-hearts.
            CHECK(step_now.hit_damage == doctest::Approx(attributes.damage));
        }
    }
    // kAttackTicks apart: a hit on the first tick, then one every 20 ticks.
    CHECK(blows.size() == 3);
    if (blows.size() == 3) {
        CHECK(blows[0] == 0);
        CHECK(blows[1] == kAttackTicks);
        CHECK(blows[2] == 2 * kAttackTicks);
    }
}

TEST_CASE("Mob loop: out of reach is no blow, and a body that steps out pays the clock") {
    const MobAttributes attributes = goblin();
    const BehaviorProfile run = profile();
    Fight fight{attributes.health};

    int32_t blows = 0;
    for (int32_t tick = 0; tick < 30; ++tick) {
        if (step(run, attributes, target_at(3.0f), fight).hit) ++blows;
    }
    CHECK(blows == 0);

    // Ten ticks in reach, ten out, then in again: the ten out still counted down, so the
    // body does not arrive with a blow primed for the moment it steps back in.
    for (int32_t tick = 0; tick < 10; ++tick) {
        step(run, attributes, target_at(1.0f), fight);
    }
    for (int32_t tick = 0; tick < 10; ++tick) {
        step(run, attributes, target_at(3.0f), fight);
    }
    const Step back = step(run, attributes, target_at(1.0f), fight);
    CHECK(back.hit);
}

TEST_CASE("Mob loop: a dead body decides nothing and hits nothing") {
    const MobAttributes attributes = goblin();
    const BehaviorProfile run = profile();
    Fight fight{0.0f};
    fight.dead = true;

    const Step answer = step(run, attributes, target_at(1.0f), fight);
    CHECK_FALSE(answer.hit);
    CHECK_FALSE(answer.chase);
    CHECK_FALSE(answer.flee);
    CHECK(answer.mode == BehaviorMode::Idle);
}

TEST_CASE("Mob loop: a badly hurt body runs instead of swinging") {
    const MobAttributes attributes = goblin();
    const BehaviorProfile run = profile();
    // The profile's own threshold is 4: at 3 it is running, and it does not swing while it
    // runs even with the target inside reach.
    Fight fight{3.0f};
    const Step answer = step(run, attributes, target_at(1.0f), fight);
    CHECK(answer.flee);
    CHECK_FALSE(answer.hit);
}

TEST_CASE("Mob loop: the player's swings kill a goblin in twelve, and the loot is its own table") {
    Fight fight{goblin().health};
    int32_t hits = 0;
    bool died = false;
    // The bare hand's half-heart, which is what a block in the hand is worth too.
    const float swing = player_swing_damage(1);
    CHECK(swing == doctest::Approx(1.0f));

    while (!fight.dead && hits < 100) {
        const HitResult result = take_player_hit(fight, swing);
        ++hits;
        died = result.died;
    }
    CHECK(hits == 12);
    CHECK(died);
    CHECK(fight.health == doctest::Approx(0.0f));

    // The hit that killed it says so once; the next one says nothing and takes nothing.
    const HitResult after = take_player_hit(fight, swing);
    CHECK_FALSE(after.died);
    CHECK(after.after == doctest::Approx(0.0f));

    // The table is keyed by the mob's own name, the game's rule.
    CHECK(std::string(loot_table_for("goblin")) == "goblin");
}

TEST_CASE("Mob loop: the same input twice is the same run") {
    const MobAttributes attributes = goblin();
    const BehaviorProfile run = profile();
    Fight first{attributes.health};
    Fight second{attributes.health};

    // A scripted fight: closing in, in reach, the player swinging every other tick.
    for (int32_t tick = 0; tick < 60; ++tick) {
        const float gap = tick < 10 ? 6.0f - 0.5f * static_cast<float>(tick) : 1.0f;
        const Step a = step(run, attributes, target_at(gap), first);
        const Step b = step(run, attributes, target_at(gap), second);
        CHECK(a.hit == b.hit);
        CHECK(a.hit_damage == b.hit_damage);
        CHECK(a.mode == b.mode);
        CHECK(first.attack_ticks == second.attack_ticks);
        if (tick % 2 == 0) {
            take_player_hit(first, 1.0f);
            take_player_hit(second, 1.0f);
        }
        CHECK(first.health == second.health);
        CHECK(first.dead == second.dead);
    }
}
