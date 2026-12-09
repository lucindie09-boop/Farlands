#ifndef FARLANDS_SIM_PARITY_HPP
#define FARLANDS_SIM_PARITY_HPP

// The headless parity run: generate a fixed region, pour water into it, step the
// fluid simulation for N ticks, and hash the blocks as it goes.
//
// This exists to prove one claim -- that nothing Godot-specific hides in the
// simulation -- and the way it proves it is that BOTH legs call this function:
// `tools/parity_sim.cpp` from a binary with no renderer and no engine in the link,
// and `ChunkManager::sim_parity` from inside a running extension. The two must
// print the same lines. The extension leg is what makes the claim; the tool alone
// would only say "this code runs here", which was never in doubt.
//
// What is fixed, so that the two processes cannot disagree by accident:
//   * the generator is constructed with default `TerrainParams`, which reads no
//     file and carries its own seeds -- the same region on every machine;
//   * the block registry is the built-in table (`initialize_default_blocks`), not
//     `data/block_definitions.json`, so neither leg depends on a file read;
//   * the fluid sim is driven by `run_ticks(1)` in a loop, never by the wall
//     clock, so the tick count is the tick count on a loaded machine;
//   * the hash box and the order of the walk are fixed by BlockHashBox.
//
// What is NOT claimed by THIS function: it steps terrain, blocks and fluid. Mobs, items,
// the player and the world updater's streaming are `world/parity_beyond.hpp`, which
// `run_sim_parity` runs after these samples and prints first.

#include "core/block_hash.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace VoxelEngine {

struct SimParityConfig {
    // Columns of chunks per side, AND a one-chunk margin around them: the flood
    // freezes at a missing chunk rather than spreading, so the margin is what
    // lets it run. The hash covers the margin too -- it is part of the region.
    int32_t columns = 2;
    int32_t chunk_y_first = 5;
    int32_t chunk_y_last = 7;
    int32_t ticks = 200;
    // How often a hash is taken. Every tick would be 200 hashes of ~400k cells.
    int32_t report_every = 20;
    // The phases beyond the simulation (`world/parity_beyond.hpp`): the streaming ring's
    // radius and the number of chunk crossings the run's fixed course takes.
    int32_t stream_radius = 6;
    int32_t stream_steps = 5;
};

struct SimParitySample {
    int32_t tick = 0;
    uint64_t hash = 0;
    int64_t fluid_pending = 0;
    int64_t fluid_cells = 0;
};

struct SimParityReport {
    std::vector<SimParitySample> samples;
    uint64_t final_hash = 0;
    int64_t chunks = 0;
    int64_t fluid_cells = 0;
    int64_t ticks_run = 0;
    int64_t region_cells = 0;
    double generate_ms = 0.0;
    double tick_ms = 0.0;

    // Where the water went, for a diff that localizes a disagreement: how many
    // cells hold each depth state (index 0 is the source), and the range of world
    // y the fluid occupies. Two legs that differ here differ in the flood; two
    // that agree here but not on the hash differ in the block ids themselves.
    int64_t fluid_depth_counts[8] = {};
    int64_t fluid_min_y = 0;
    int64_t fluid_max_y = 0;
    // Two hashes over the fluid cells alone, in walk order: where they are, and
    // which block id sits there. A leg that matches on the first and not the
    // second wrote a different id into the same cell.
    uint64_t fluid_position_hash = 0;
    uint64_t fluid_id_hash = 0;
    // The registry the run was handed, by content: block count and a hash of
    // every id -> name pair. Two legs with different registries still compare
    // equal on the name-based hash, and this line is how a reader tells which
    // case they are looking at.
    int64_t registry_blocks = 0;
    uint64_t registry_fingerprint = 0;

    // The lines for the three phases beyond the simulation: the streaming ring, the player
    // and the item drops. Held as text because they are compared, not summarised, and
    // printed BEFORE this report's samples so this report's final line stays the last one.
    std::string beyond_text;
};

// Builds the region, pours the water, ticks and hashes. Deterministic: the same
// config gives the same report in any process, on any machine, every run.
[[nodiscard]] SimParityReport run_sim_parity(const SimParityConfig& config);

// The comparable text: a header line, one line per sample, a final line. No
// timing and no machine detail, because the whole point is a `diff` between two
// processes.
[[nodiscard]] std::string format_sim_parity(const SimParityReport& report);

} // namespace VoxelEngine

#endif // FARLANDS_SIM_PARITY_HPP
