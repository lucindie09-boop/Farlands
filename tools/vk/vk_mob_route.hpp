#ifndef FARLANDS_VK_MOB_ROUTE_HPP
#define FARLANDS_VK_MOB_ROUTE_HPP

// -----------------------------------------------------------------------------
// V1's mob route: one planned way along the game's own nav field.
//
// `src/pathfinding/nav_field.*` is the rule -- a bounded backward Dijkstra from the goal,
// answering every body that chases it -- and this is the adapter: it classifies the streamed
// world with the game's one block-to-cell rule (`src/pathfinding/block_class.hpp`), builds
// the field around the two ends, and hands back the waypoints as world positions.
//
// Godot-free and map-agnostic on purpose: the demo builds the same field over a small
// synthetic world, so the route a goblin walks can be printed by a machine with no window.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/chunk_map.hpp"
#include "pathfinding/nav_view.hpp"

#include <vector>

namespace vk1 {
namespace detail {

// The world's cells as the planner reads them. A cell in a chunk the map has not built reads
// as AIR there; the field's bound is what keeps a route inside the loaded ring in practice.
[[nodiscard]] VoxelEngine::nav::NavView::Sampler sampler_for(const VoxelEngine::ChunkMap& map);

// A route from `feet` to `goal`, in world blocks, the first step first: one waypoint per cell,
// at the centre of the support block's top (where a body's feet rest). `body_height` is the
// body's own, so a goblin walks under a roof the player cannot. False when the field does not
// hold the body -- no surface under its feet, or the goal out of reach of the box -- which the
// caller answers by walking straight at the target, as V1 did before there was a planner.
[[nodiscard]] bool plan_route(const VoxelEngine::nav::NavView::Sampler& sampler,
                              const farlands::Vec3& feet, const farlands::Vec3& goal,
                              float body_height, std::vector<farlands::Vec3>& out);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOB_ROUTE_HPP
