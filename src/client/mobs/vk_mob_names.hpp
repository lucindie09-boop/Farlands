#ifndef FARLANDS_VK_MOB_NAMES_HPP
#define FARLANDS_VK_MOB_NAMES_HPP

// -----------------------------------------------------------------------------
// The names the client uses for the engine's mob simulation and item drops.
//
// The simulation moved into the engine-free core (`src/engine/mobs`,
// `src/engine/item_drops.*`) so it links into the tests and the headless probes
// with no renderer. These are only aliases: every type below is `VoxelEngine`'s,
// and this header exists so the call sites that already say `MobSim`, `ItemDrops`
// or `nav_trace::` keep saying it inside `vk1::detail`.
// -----------------------------------------------------------------------------

#include "engine/item_drops.hpp"
#include "engine/mobs/mob_body.hpp"
#include "engine/mobs/mob_files.hpp"
#include "engine/mobs/mob_head.hpp"
#include "engine/mobs/mob_route.hpp"
#include "engine/mobs/mob_sim.hpp"
#include "engine/mobs/mob_spawn.hpp"
#include "engine/mobs/mob_steer.hpp"
#include "engine/mobs/mob_steer_internal.hpp"
#include "engine/mobs/nav_trace.hpp"

namespace vk1 {
namespace detail {

using VoxelEngine::MobBody;
using VoxelEngine::MobSim;
using VoxelEngine::MobSpawner;
using VoxelEngine::MobTarget;
using VoxelEngine::ItemDrop;
using VoxelEngine::ItemDrops;
using VoxelEngine::abandon_route;
using VoxelEngine::cells_to_waypoints;
using VoxelEngine::plan_route;
using VoxelEngine::route_drop_traced;
using VoxelEngine::run_mob_demo;
using VoxelEngine::run_mob_loot_demo;
using VoxelEngine::standing_cell;
using VoxelEngine::steer_route;
using VoxelEngine::walk_line_clear;
using VoxelEngine::RouteGiveup;
using VoxelEngine::SteerContext;

namespace mob_files = VoxelEngine::mob_files;
namespace mob_head = VoxelEngine::mob_head;
namespace nav_trace = VoxelEngine::nav_trace;
namespace steer = VoxelEngine::steer;

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOB_NAMES_HPP
