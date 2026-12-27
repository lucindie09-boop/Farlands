#ifndef FARLANDS_GAME_SESSION_HPP
#define FARLANDS_GAME_SESSION_HPP

// -----------------------------------------------------------------------------
// The single game-session object between the simulation and whatever presents it.
//
// A `GameSession` owns ALL of the simulated state as one object: the streamed
// world (`WorldSession`), the player's inventory, the item drops and the mob
// simulation. A client attaches a renderer to `world` through the
// `render::RenderDevice` seam and drives `world.tick(eye, dt)`; a dedicated server
// or a headless harness does the same with a recording device and no window at
// all. Nothing in here knows what draws it.
//
// Member order is destruction order: the world is declared first so it is
// destroyed LAST, after the entities that hold pointers into its chunk map and
// thread pool.
// -----------------------------------------------------------------------------

#include "core/inventory.hpp"
#include "engine/item_drops.hpp"
#include "engine/mobs/mob_sim.hpp"
#include "world/world_session.hpp"

namespace VoxelEngine {

struct GameSession {
    WorldSession world;
    Inventory inventory;
    ItemDrops drops;
    MobSim mobs;
};

} // namespace VoxelEngine

#endif // FARLANDS_GAME_SESSION_HPP
