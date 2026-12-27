#ifndef FARLANDS_VK_MOB_STEER_HPP
#define FARLANDS_VK_MOB_STEER_HPP

// -----------------------------------------------------------------------------
// V1's mob steering: walking the route, and the moves a route asks for that a
// plain "wish at the next cell" gets wrong.
//
// This is `src/godot_bindings/goblin_move.cpp` + `goblin_ground.cpp` ported onto
// V1's body: the arrival test, the hop across a gap, the corner press, the
// climb's press and give-up, the rise refusal, the swim's route and shore, and
// the level check that drops a route the ground moved under. Every probe goes
// through `CollisionResolver` -- the same predicates the sim's own movement
// uses -- so a walker and the physics can never disagree about what a wall, a
// floor or a pond is.
//
// V1's route is a list of FEET waypoints (`cells_to_waypoints`: cell centre x/z,
// support block's top as y) where the game's `route_` is a list of SUPPORT
// cells. The helpers in `vk_mob_steer_internal.hpp` translate: a waypoint's
// support cell is (floor(x), floor(y)-1, floor(z)), and `cell.y + 1.0` -- the
// game's standing height -- is the waypoint's own y.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/chunk_map.hpp"

namespace vk1 {
namespace detail {

struct MobBody;

// What the swim's target branches need to know (`_swim`'s enemy/closing reads):
// the fight target's feet-level point (the player's eye works -- only x/z are
// used), whether the target stands in liquid, and whether the body is pressing
// (the policy's `press`, the game's `closing_`). Null enemy_at = no target.
struct SteerContext {
    const farlands::Vec3* enemy_at = nullptr;
    bool wet_target = false;
    bool closing = false;
};

// The cell this body is STANDING ON rather than merely inside (`_standing_cell`):
// its own column when that has a floor at its feet, else the nearest neighbour
// whose floor is under the box -- a body at a lip's edge is carried by the cells
// its box overlaps, and a plan asked from the hole column starts on the pit floor.
[[nodiscard]] farlands::Vec3 standing_cell(const VoxelEngine::ChunkMap& map,
                                           const farlands::Vec3& feet);

// Whether a body could walk the straight line `feet` -> `target` without meeting a
// block: the chase's beeline probe. Every cell the body's column would pass through
// is asked of the same resolver the sim moves with, so a clear answer is a walk the
// physics takes. Any solid cell means the route -- with its hops and climbs -- is the
// answer instead of a straight wish.
[[nodiscard]] bool walk_line_clear(const VoxelEngine::ChunkMap& map,
                                   const farlands::Vec3& feet,
                                   const farlands::Vec3& target, float body_h);

// One tick of route walking, the game's `_steer`/`_walk`/`_swim`: eats arrived
// waypoints, sets `body.wish`, and raises `body.jump_pressed` for the jumps the
// walk decided on. Called from `step_body` while a route has cells left or the
// body is in water.
void steer_route(MobBody& body, const VoxelEngine::ChunkMap& map,
                 const farlands::Vec3& feet, const SteerContext* ctx);

// `needs_replan_`/`replan_reason_`'s trace half: a route dropped with its reason
// word, counted for the summary and said as an event.
void route_drop_traced(MobBody& body, const char* reason, const farlands::Vec3& feet);

// `_abandon_route`: the route, the pending job, the wish and the walk clocks all
// go together -- what `stop_walking`, a give-up and a level slip share.
void abandon_route(MobBody& body);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOB_STEER_HPP
