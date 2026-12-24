#ifndef FARLANDS_VK_DUMMY_HPP
#define FARLANDS_VK_DUMMY_HPP

// -----------------------------------------------------------------------------
// The combat dummy: the rigid body a player can punch, and the first thing in V1 that
// answers a swing other than a block or a goblin.
//
// The game's is `PoseCloneDebug` (`src/godot_bindings/pose_clone_debug.cpp`): the player's own
// model, frozen, put down by the dummy egg, with its own health and its own going-away. V1's
// is the same picture from the same table -- `render/player_model.hpp`'s six boxes, the ones
// the third-person body draws -- with no walk, no aim and no second arm, because a dummy does
// not move and a body that stood still would only be a slower thing to hit.
//
// One object a process, like the far-hole fill and the liquid strip: the egg that makes it is
// in the item-use path, the swing that hits it is in the edit path, and the draw is in the
// frame's pass list, three files that share nothing else. The alternative -- a handle threaded
// through all three -- is the same state with more places to keep in step.
//
// It is NOT a mob: no sim, no route, no crowd, no loot. It stands where it was put, it takes
// the player's swings, and at zero half-hearts it is gone.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"

namespace vk1 {

class Overlay;

namespace detail {

// Puts the dummy down at `feet` (the block-space position of its soles), facing `facing` -- the
// player who placed it -- with a full 20 half-hearts. A second call replaces the one standing:
// the egg is a placement, not a second body. False only for a position that is not a number;
// the cell itself is the caller's, picked from the body's feet or the aimed face.
bool dummy_spawn(const float feet[3], float facing);

// Removes it, and says nothing: the caller is the one that wants the line.
void dummy_clear();

[[nodiscard]] bool dummy_alive();

// Where it stands, when it does.
[[nodiscard]] bool dummy_feet(float out[3]);

// The aim ray's own test, in world blocks: true when the segment from `origin` along
// `direction` meets the body's box inside `reach`. The box is the game's own body hitbox, 0.6 by
// 0.6 by 1.8 -- not the drawn figure's wider arms.
[[nodiscard]] bool dummy_aimed(const float origin[3], const float direction[3], double reach);

// The same test's distance along the ray, so the caller can compare it with a block's: a dummy
// behind a wall is further away than the wall. Negative when the ray meets it and does not.
[[nodiscard]] float dummy_aimed_at(const float origin[3], const float direction[3], double reach);

// One player swing on it, in half-hearts (the held item's own number, `mob_loop::
// player_swing_damage`). Returns what it took -- 0 when the ray missed -- and prints the line
// the run reads. At zero it is gone.
float dummy_swing(const float origin[3], const float direction[3], double reach,
                  float half_hearts);

// How much of it is left, in half-hearts, for a caller that reports it.
[[nodiscard]] float dummy_health();

// Every visible face of its six boxes, into the overlay's solid batch. Solid, not a mark: a
// dummy is a body in the world, so its near faces hide its far ones and terrain behind it is
// hidden by it, which is what `add_solid_quad`'s depth write is for.
void dummy_draw(Overlay& overlay, const farlands::Vec3& eye);

// `--dummy-demo`: the rules above, printed with no window and no device -- the body put down,
// the ray's four answers, the swings' arithmetic and the body's going away.
int run_dummy_demo();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_DUMMY_HPP
