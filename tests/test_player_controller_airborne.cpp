#include "doctest.h"

#include "player_controller_test_support.hpp"

#include "core/block_types.hpp"
#include "core/chunk_map.hpp"
#include "core/chunk_types.hpp"
#include "engine/collision_resolver.hpp"
#include "engine/player_controller.hpp"

#include <cmath>
#include <cstring>

using namespace VoxelEngine;
using namespace player_controller_test;

namespace {

constexpr int kHopLaunchTop = 10;  // stone up to y = 9, so the launch surface is y = 10

// One chunk: stone columns topped at kHopLaunchTop with the column at x == 1 empty, which is a
// one-cell trench running the whole z axis. The far side is level with the near one.
void fill_gap_world(ChunkMap& cm) {
    BlockRegistry::get_instance().initialize_default_blocks();
    auto d = std::make_unique<ChunkData>();
    for (int x = 0; x < 32; ++x)
        for (int z = 0; z < 32; ++z) {
            if (x == 1) continue;
            for (int y = 0; y < kHopLaunchTop; ++y) d->set_block(x, y, z, BlockIDs::STONE);
        }
    cm.insert(cm.get_chunk_key(0, 0, 0), make_test_chunk(std::move(d)));
}

// Walk east at `mult` and press jump once, when the lip of the trench is inside `lead` blocks.
// Answers whether the body ended up standing on the far side of the gap.
bool clears_gap(float mult, float lead) {
    ChunkMap cm;
    fill_gap_world(cm);
    CollisionResolver cr(&cm);
    PlayerSim pc;
    pc.reset(farlands::Vec3(0.5f, static_cast<float>(kHopLaunchTop), 0.5f));
    PlayerInput in;
    in.wish_direction = farlands::Vec3{1.0f, 0.0f, 0.0f};
    bool jumped = false;
    for (int i = 0; i < 40; ++i) {
        in.jump_pressed = false;
        if (!jumped && pc.is_on_floor() && (1.0f - pc.get_position().x) <= lead) {
            in.jump_pressed = true;
            jumped = true;
        }
        pc.accumulate_and_tick(1.0 / 20.0, in, cr, 0.6f, mult);
    }
    return pc.is_on_floor() && pc.get_position().x > 1.7f &&
           std::abs(pc.get_position().y - static_cast<float>(kHopLaunchTop)) < 0.1f;
}

} // namespace

TEST_CASE("A mob's own pace clears a one-cell gap, with the jump timed at the lip") {
    // The measurement behind the mob hop's lead window (mob_jump::kHopLeadTicks /
    // kHopMinSpeed). A goblin wanders at 0.6 of the player's pace, and the arc has to be launched from the lip:
    // pressed two and a half ticks of travel out (`mob_jump::kHopLeadTicks`) it lands on the far
    // side, pressed three and a half ticks out the arc falls short and the body drops into the
    // gap. That is why the walker's window is in ticks of the body's own travel, not in blocks.
    // The collision box's max faces sit 1 cm inside the body (`is_aabb_solid_fast`), so
    // the body must overlap the far lip by 1 cm before it is held there: the old edge
    // at 0.30 blocks passed only because touching the lip counted as standing on it.
    const float idle = 0.30f * 9.52f * 0.6f / 4.317f;
    CHECK(clears_gap(idle, 0.20f));
    CHECK_FALSE(clears_gap(idle, 0.30f));
    CHECK_FALSE(clears_gap(idle, 0.45f));
    // ...and a chase's pace has room for a longer lead, which is what the tick window buys.
    const float chase = 0.30f * 9.52f * 1.0f / 4.317f;
    CHECK(clears_gap(chase, 0.36f));
}

TEST_CASE("Player step-up disabled while airborne or jumping") {
    BlockRegistry::get_instance().initialize_default_blocks();
    ChunkMap cm;
    {
        auto d = std::make_unique<ChunkData>();
        // Synthetic obstruction: block at y=0, empty at y=1
        d->set_block(0, 0, 0, BlockIDs::STONE);
        cm.insert(cm.get_chunk_key(0, 0, 0), make_test_chunk(std::move(d)));
    }
    CollisionResolver cr(&cm);

    // Test 1: Airborne player should not step up
    PlayerSim pc_airborne;
    pc_airborne.reset(farlands::Vec3{0.5f, 2.0f, 0.5f});  // Start in air above the block
    PlayerInput move_toward;
    move_toward.wish_direction = farlands::Vec3{0.0f, 0.0f, -0.5f};  // Move toward block

    // Simulate falling into the block — should NOT step up
    for (int i = 0; i < 10; ++i) {
        pc_airborne.accumulate_and_tick(1.0 / 20.0, move_toward, cr, 0.6f);
    }
    // Player should land on top of the block (y=1.0) or below, but stepped_up
    // should be false because on_floor_ was false when the step-up check ran
    CHECK(pc_airborne.get_position().y <= 1.1f);

    // Test 2: Jumping player should not step up on the jump tick
    ChunkMap cm2;
    {
        auto d = std::make_unique<ChunkData>();
        // Create a step at y=1 (player starts at y=1.0 on floor at y=0)
        d->set_block(0, 0, 0, BlockIDs::STONE);
        d->set_block(1, 0, 0, BlockIDs::STONE);  // Step at x=1
        cm2.insert(cm2.get_chunk_key(0, 0, 0), make_test_chunk(std::move(d)));
    }
    CollisionResolver cr2(&cm2);

    PlayerSim pc_jump;
    pc_jump.reset(farlands::Vec3{0.5f, 1.0f, 0.5f});  // On floor at y=0

    // Settle
    PlayerInput idle;
    for (int i = 0; i < 5; ++i) {
        pc_jump.accumulate_and_tick(1.0 / 20.0, idle, cr2);
    }
    CHECK(pc_jump.is_on_floor());

    // Jump while moving toward a step — should NOT step up on the jump tick
    // because velocity_.y > 0 after jump impulse
    PlayerInput jump_and_move;
    jump_and_move.wish_direction = farlands::Vec3{0.5f, 0.0f, 0.0f};  // Move toward step at x=1
    jump_and_move.jump_pressed = true;

    pc_jump.accumulate_and_tick(1.0 / 20.0, jump_and_move, cr2, 0.6f);

    // On the jump tick, step-up should be disabled (velocity_.y = JUMP_VELOCITY > 0)
    // Player should be airborne, not stepped up
    CHECK(pc_jump.get_velocity().y > 0.0f);  // Jump impulse applied
    CHECK(!pc_jump.is_on_floor());  // Airborne after jump
}

TEST_CASE("Fall damage: vanilla jump lands safely") {
    ChunkMap cm;
    fill_flat_floor(cm);
    CollisionResolver cr(&cm);

    PlayerSim pc;
    pc.reset(farlands::Vec3{0.5f, 1.0f, 0.5f});

    // Settle on floor
    PlayerInput idle;
    for (int i = 0; i < 5; ++i) {
        pc.accumulate_and_tick(1.0 / 20.0, idle, cr);
    }
    CHECK(pc.is_on_floor());

    // Vanilla jump apex is ~1.25 blocks — well under the 3-block safe fall
    PlayerInput jump_input;
    jump_input.jump_pressed = true;
    pc.accumulate_and_tick(1.0 / 20.0, jump_input, cr);
    for (int i = 0; i < 40 && !pc.is_on_floor(); ++i) {
        pc.accumulate_and_tick(1.0 / 20.0, idle, cr);
    }
    CHECK(pc.is_on_floor());
    CHECK(pc.consume_pending_fall_damage() == 0);
}

TEST_CASE("Fall damage: 7.5-block drop deals 4 half-hearts") {
    ChunkMap cm;
    fill_flat_floor(cm);
    CollisionResolver cr(&cm);

    // Floor top surface sits at y=1, so starting at y=8.5 is a 7.5-block fall
    // -> floor(7.5 - 3) = 4 half-hearts. A non-integer height keeps the
    // assertion away from a damage boundary where fp noise could flip the
    // floor() (e.g. an exact 5-block fall accumulating as 4.9999996).
    PlayerSim pc;
    pc.reset(farlands::Vec3{0.5f, 8.5f, 0.5f});

    PlayerInput idle;
    for (int i = 0; i < 60 && !pc.is_on_floor(); ++i) {
        pc.accumulate_and_tick(1.0 / 20.0, idle, cr);
    }
    CHECK(pc.is_on_floor());

    CHECK(pc.get_fall_distance() == doctest::Approx(0.0f));
    CHECK(pc.consume_pending_fall_damage() == 4);
    CHECK(pc.consume_pending_fall_damage() == 0);  // consumed exactly once
}

TEST_CASE("Fall damage: the threshold and the price are the body's own") {
    ChunkMap cm;
    fill_flat_floor(cm);
    CollisionResolver cr(&cm);

    // A body that may drop five blocks and pays half price past that: from y = 8.5 the fall is
    // 7.5, so floor(7.5 - 5) = 2 half-hearts of damage at half price, which is one. The same
    // fall costs the player's own numbers four (the case above), so what this pins is the
    // knob and not the fall.
    PlayerSim pc;
    pc.set_safe_fall_distance(5.0f);
    pc.set_fall_damage_multiplier(0.5f);
    pc.reset(farlands::Vec3{0.5f, 8.5f, 0.5f});

    PlayerInput idle;
    for (int i = 0; i < 60 && !pc.is_on_floor(); ++i) {
        pc.accumulate_and_tick(1.0 / 20.0, idle, cr);
    }
    CHECK(pc.is_on_floor());
    CHECK(pc.consume_pending_fall_damage() == 1);

    // A body that may fall further than it is dropped takes nothing at all, where the player's
    // three-block line would have charged it four.
    PlayerSim hardy;
    hardy.set_safe_fall_distance(8.0f);
    hardy.reset(farlands::Vec3{0.5f, 8.5f, 0.5f});
    for (int i = 0; i < 60 && !hardy.is_on_floor(); ++i) {
        hardy.accumulate_and_tick(1.0 / 20.0, idle, cr);
    }
    CHECK(hardy.is_on_floor());
    CHECK(hardy.consume_pending_fall_damage() == 0);
}

TEST_CASE("Fall damage: teleport reset clears pending damage") {
    ChunkMap cm;
    fill_flat_floor(cm);
    CollisionResolver cr(&cm);

    PlayerSim pc;
    pc.reset(farlands::Vec3{0.5f, 8.5f, 0.5f});
    pc.reset(farlands::Vec3{0.5f, 1.0f, 0.5f});  // mid-fall teleport

    PlayerInput idle;
    for (int i = 0; i < 10; ++i) {
        pc.accumulate_and_tick(1.0 / 20.0, idle, cr);
    }
    CHECK(pc.is_on_floor());
    CHECK(pc.consume_pending_fall_damage() == 0);
}
