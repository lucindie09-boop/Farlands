#ifndef FARLANDS_PARITY_BEYOND_HPP
#define FARLANDS_PARITY_BEYOND_HPP

// The parity surfaces beyond the simulation: the streaming ring, the player, the item
// drops, the mob loop and the walk cycle.
//
// `world/sim_parity.hpp` steps terrain, blocks and fluid, and says in its own comment that
// mobs, items, the player and the streaming around the world are "the next parity surface,
// not a defect in this one". This is that surface.
//
// Each phase runs the GAME'S OWN code, not a model of it:
//   * streaming   -- `world/stream_ring.hpp`, the disc and its order that
//                    `WorldUpdater`'s sweep list is built from;
//   * the player  -- `engine/player_controller.hpp`'s `PlayerSim` over the game's own
//                    `CollisionResolver`, on a scripted input;
//   * the items   -- `engine/item_body_solver.hpp` for the motion, `core/item_body_shape`
//                    for the body, `core/item_drop_life` for the merge, the collect
//                    flight and the fade, and the inventory's own `can_add_block` for the
//                    pickup;
//   * the mobs    -- `core/mob_loop` for the fight, `core/mob_hurt`, `core/mob_spawn_rule`,
//                    `core/mob_jump`, `core/mob_pace` and `core/loot_table`, on the game's
//                    own `data/` tables, the same scenario `--mob-demo` runs;
//   * the anim    -- `core/mob_rig`'s eased swing, `core/clip_blend`'s weights,
//                    `core/clip_retarget`'s track match and `core/pose_table`'s baked
//                    cycle, on a scripted speed profile.
// The two legs call the same functions -- `tools/parity_sim.cpp` from a process with no
// engine in the link, `ChunkManager::sim_parity` from inside the extension -- so the same
// text says nothing here needs Godot.
//
// What it does NOT cover: the worker pool, the mesh upload and the unload pass. Streaming
// here is the POLICY (which columns, in which order, and what enters the disc); the
// machinery that carries it out is measured by the client's own `[v1] stream:` line, not
// by a hash.

#include <cstdint>
#include <string>

namespace VoxelEngine {

struct BeyondParityConfig {
    // The streaming ring's radius and the number of steps the player's chunk is moved
    // through: the course is fixed in the run, not passed in, so two legs cannot be given
    // different ones by accident.
    int32_t stream_radius = 6;
    int32_t stream_steps = 5;
    // How many 20 Hz ticks the player walks for, and how often a line is printed.
    int32_t player_ticks = 100;
    int32_t report_every = 20;
};

struct BeyondParityReport {
    // Every line the run prints, `[parity]`-prefixed, in phase order: stream, player,
    // items.
    std::string text;
    // What the phases found, for a caller that wants the numbers and not the text.
    int32_t stream_columns = 0;
    int32_t stream_entering = 0;
    int32_t player_ticks = 0;
    // Where the walk ended, in blocks: the distance from where it started.
    float player_walked = 0.0f;
    // The second walk, on a non-zero heading so the sprint-jump boost's direction is pinned
    // (at yaw 0 the boost has no X term and a mirrored convention looks correct).
    int32_t player_yaw_ticks = 0;
    float player_yaw_walked = 0.0f;
    int32_t item_piles = 0;
    int32_t item_count = 0;
    int32_t item_merged = 0;
    int32_t item_taken = 0;
    // The sampled lines the mob and anim phases printed; zero when their config was
    // missing and the phase printed only its `config=missing` line.
    int32_t mob_ticks = 0;
    int32_t anim_ticks = 0;
};

// Runs all five phases on their own scratch region. Deterministic: the same config
// gives the same text in any process, on any machine, every run.
[[nodiscard]] BeyondParityReport run_beyond_parity(const BeyondParityConfig& config);

} // namespace VoxelEngine

#endif // FARLANDS_PARITY_BEYOND_HPP
