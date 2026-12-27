// `v1_probes`: the headless half of V1. Every flag that runs a check and exits without
// opening the game lives here, in `src/client/probes/`, so `bin/vulkan_v1` carries only the
// game and its in-world diagnostics. The probes link the same game code -- the demos call
// the HUD's, the mobs' and the menu's own entry points -- they just never create a window.
//
// A probe that checks a result exits nonzero on a mismatch, so a script can gate on it.
// Anything that needs a world, a window or a GPU is not a probe and stays in the game.

#pragma once

#include <string>

namespace vk1 {
namespace detail {

// `--shift-demo`: one shift-click and one shift-drag through the pack's own rule. A free
// function rather than a `Hud` method: the demo is a probe, and the HUD keeps no demo state.
int run_shift_demo();

// `--mob-loot-demo`: one body, one pile at its feet, the take and the throw, printed. A free
// function rather than a `Mobs` method, friend to it for the private take rule it drives.
// The mob simulation is the engine's now (`engine/mobs/mob_sim.hpp`), so the demo is
// `VoxelEngine`'s and declared there.

// `--parity`: the simulation parity report, the same `run_sim_parity` `bin/parity_sim` and
// the extension's `sim_parity` run. `argc`/`argv` are the flags after `--parity` itself.
int run_parity_probe(int argc, char** argv);

} // namespace detail
} // namespace vk1

namespace VoxelEngine {
void run_mob_demo();
int run_mob_loot_demo();
} // namespace VoxelEngine
