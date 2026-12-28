#include "doctest.h"

#include "core/mob_hurt.hpp"
#include "core/mob_jump.hpp"
#include "core/mob_spawn_rule.hpp"

// The extraction's own test: the numbers moved out of the Godot node are the node's numbers, and
// the three rules answer what their functions say. If the node's header changes, the asserts here
// fail before a run can drift.

using VoxelEngine::DamageSource;
using VoxelEngine::mob_hurt::Window;
using VoxelEngine::mob_jump::Query;
using VoxelEngine::spawn_rule::Decision;

TEST_CASE("mob loop: the extracted numbers are the game's own") {
    // The hurt window, from engine/player_damage.hpp.
    CHECK(VoxelEngine::kHurtResistTime == 20);
    CHECK(VoxelEngine::kHurtResistWindow == 10);
    CHECK(VoxelEngine::kHurtAnimTime == 10);
    // The jump decisions' numbers: the game's own values, carried by core/mob_jump.hpp.
    CHECK(VoxelEngine::mob_jump::kHopLeadTicks == 2.5);
    CHECK(VoxelEngine::mob_jump::kHopMinSpeed == 0.078);
    CHECK(VoxelEngine::mob_jump::kRunupTicks == 8);
    CHECK(VoxelEngine::mob_jump::kHopRunupLimit == 3);
    CHECK(VoxelEngine::mob_jump::kCornerJumpLead == 0.4);
    CHECK(VoxelEngine::mob_jump::kCornerPress == 0.6);
}

TEST_CASE("mob loop: a hurt window opens for twenty ticks and a flurry lands its excess") {
    Window window;
    CHECK(window.resist_ticks == 0);

    const auto first = VoxelEngine::mob_hurt::land(window, 4.0f);
    CHECK(first.lands);
    CHECK(first.amount == doctest::Approx(4.0f));
    CHECK(window.resist_ticks == VoxelEngine::kHurtResistTime);
    CHECK(window.anim_ticks == VoxelEngine::kHurtAnimTime);

    // Inside the first half: a smaller or equal hit does not land at all.
    const auto small = VoxelEngine::mob_hurt::land(window, 3.0f);
    CHECK_FALSE(small.lands);
    CHECK(small.amount == doctest::Approx(0.0f));
    // A larger one lands only by its excess.
    const auto bigger = VoxelEngine::mob_hurt::land(window, 6.0f);
    CHECK(bigger.lands);
    CHECK(bigger.amount == doctest::Approx(2.0f));

    // Ten ticks in, the second half takes anything.
    for (int i = 0; i < VoxelEngine::kHurtResistWindow; ++i) VoxelEngine::mob_hurt::tick(window);
    CHECK(window.resist_ticks == VoxelEngine::kHurtResistWindow);
    const auto again = VoxelEngine::mob_hurt::land(window, 1.0f);
    CHECK(again.lands);
    CHECK(again.amount == doctest::Approx(1.0f));

    // The clocks never go below zero, and a shut window forgets the largest hit.
    for (int i = 0; i < 100; ++i) VoxelEngine::mob_hurt::tick(window);
    CHECK(window.resist_ticks == 0);
    CHECK(window.anim_ticks == 0);
    CHECK(window.largest == doctest::Approx(0.0f));
}

TEST_CASE("mob loop: the hit flash opens on a landed hit and on the world's own hurt") {
    Window window;
    CHECK(VoxelEngine::mob_hurt::flash_amount(window, 0.0f) == doctest::Approx(0.0f));

    VoxelEngine::mob_hurt::land(window, 4.0f);
    // Full the instant it lands, easing by the sub-tick fraction, gone with the window.
    CHECK(VoxelEngine::mob_hurt::flash_amount(window, 0.0f) == doctest::Approx(1.0f));
    CHECK(VoxelEngine::mob_hurt::flash_amount(window, 0.5f) == doctest::Approx(0.95f));
    for (int i = 0; i < VoxelEngine::kHurtAnimTime; ++i) VoxelEngine::mob_hurt::tick(window);
    CHECK(VoxelEngine::mob_hurt::flash_amount(window, 0.0f) == doctest::Approx(0.0f));
    // The flash is done but the flurry rule's clock is not: it runs to its own end.
    for (int i = 0; i < VoxelEngine::kHurtResistTime; ++i) VoxelEngine::mob_hurt::tick(window);
    CHECK(window.resist_ticks == 0);

    // The ungated hurt opens only the animation clock: it flashes, and the flurry
    // rule's resistance window stays shut.
    VoxelEngine::mob_hurt::flash_only(window);
    CHECK(window.anim_ticks == VoxelEngine::kHurtAnimTime);
    CHECK(window.resist_ticks == 0);
    CHECK(VoxelEngine::mob_hurt::flash_amount(window, 0.0f) == doctest::Approx(1.0f));
    const auto next = VoxelEngine::mob_hurt::land(window, 4.0f);
    CHECK(next.lands);
    CHECK(next.amount == doctest::Approx(4.0f));
}

TEST_CASE("mob loop: armor on the receiver cuts the hit, and zero armor does not") {
    Window bare;
    DamageSource hit;
    hit.amount = 6.0f;
    const float unarmored = VoxelEngine::mob_hurt::hurt_body(bare, hit, 0.0f);
    CHECK(unarmored == doctest::Approx(6.0f));

    Window armored;
    const float with_armor = VoxelEngine::mob_hurt::hurt_body(armored, hit, 20.0f);
    CHECK(with_armor < unarmored);
    CHECK(with_armor == doctest::Approx(VoxelEngine::apply_armor(6.0f, 20.0f)));

    // The same window refuses a second equal hit, armor or not.
    const float second = VoxelEngine::mob_hurt::hurt_body(armored, hit, 20.0f);
    CHECK(second == doctest::Approx(0.0f));
}

TEST_CASE("mob loop: the spawn rule waits its interval, respects the cap and keeps its distance") {
    using VoxelEngine::spawn_rule::decide;
    VoxelEngine::spawn_rule::Query query;
    query.alive = 0;
    query.tick = 1000;
    query.last_spawn_tick = 1000;
    query.world_settled = true;

    // The tick of a spawn is not the tick of another.
    CHECK_FALSE(decide(query).spawn);
    query.tick = 1000 + VoxelEngine::spawn_rule::kIntervalTicks;
    const Decision first = decide(query);
    CHECK(first.spawn);
    CHECK(first.ring == VoxelEngine::spawn_rule::kMinDistanceBlocks);

    // At the cap: no spawn, however long it has been.
    query.alive = VoxelEngine::spawn_rule::kCap;
    query.tick = 100000;
    CHECK_FALSE(decide(query).spawn);

    // No ground, or a dead player: no spawn.
    query.alive = 0;
    query.world_settled = false;
    CHECK_FALSE(decide(query).spawn);
    query.world_settled = true;
    query.player_alive = false;
    CHECK_FALSE(decide(query).spawn);

    // The ring grows with the crowd and never passes the far edge.
    query.player_alive = true;
    for (int32_t alive = 0; alive < VoxelEngine::spawn_rule::kCap; ++alive) {
        query.alive = alive;
        const int32_t ring = decide(query).ring;
        CHECK(ring >= VoxelEngine::spawn_rule::kMinDistanceBlocks);
        CHECK(ring <= VoxelEngine::spawn_rule::kMaxDistanceBlocks);
    }
}

TEST_CASE("mob loop: a body jumps at a step, at a corner, and when its run-up is spent") {
    using VoxelEngine::mob_jump::wants_jump;
    Query query;
    query.speed = 0.2;
    query.next_rise = 1.0;
    query.distance = 0.3;  // inside speed * kHopLeadTicks (0.5)
    CHECK(wants_jump(query));

    // Too slow, too far, or off the ground: no jump.
    query.speed = 0.05;
    CHECK_FALSE(wants_jump(query));
    query.speed = 0.2;
    query.distance = 2.0;
    CHECK_FALSE(wants_jump(query));
    query.distance = 0.3;
    query.on_ground = false;
    CHECK_FALSE(wants_jump(query));

    // A corner: pressed, with the route rising after it.
    Query corner;
    corner.on_ground = true;
    corner.pressed = true;
    corner.route_rises = true;
    corner.distance = 0.5;
    CHECK(wants_jump(corner));
    corner.route_rises = false;
    CHECK_FALSE(wants_jump(corner));

    // A rise it has run up at for the whole window.
    Query runup;
    runup.next_rise = 1.0;
    runup.runup_ticks = VoxelEngine::mob_jump::kRunupTicks;
    CHECK(wants_jump(runup));
    runup.runup_ticks = 0;
    runup.speed = 0.0;
    CHECK_FALSE(wants_jump(runup));
}
