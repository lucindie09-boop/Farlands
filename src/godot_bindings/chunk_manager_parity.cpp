// The extension's leg of the simulation parity check.
//
// It runs the same function `tools/parity_sim.cpp` runs (world/sim_parity.hpp) and
// returns the same text, inside a process that has the engine loaded. That is the
// whole proof: the simulation, its generator, its fluid rules and its hash produce
// identical numbers here and there, so nothing Godot-specific is hiding in them.
//
// It does not touch the live `controller`: the run builds its own scratch world, so
// calling it cannot disturb the game's world, its locks or its queue. The probe that
// calls it (`probes/probe_sim_parity.gd`) instantiates the node without adding it to
// a tree, and never steps a frame.

#include "godot_bindings/chunk_manager.hpp"

#include "world/sim_parity.hpp"

#include <string>

using namespace godot;
using namespace VoxelEngine;

String ChunkManager::sim_parity(int32_t ticks) const {
    SimParityConfig config;
    // The probe passes the tick count it wants compared; zero or less means the
    // default, so the two legs agree when the probe does not care.
    if (ticks > 0) config.ticks = ticks;
    const SimParityReport report = run_sim_parity(config);
    const std::string text = format_sim_parity(report);
    return String(text.c_str());
}
