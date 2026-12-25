#ifndef FARLANDS_VK_MOB_STEER_INTERNAL_HPP
#define FARLANDS_VK_MOB_STEER_INTERNAL_HPP

// -----------------------------------------------------------------------------
// What `vk_mob_steer.cpp` (the walk) and `vk_mob_steer_swim.cpp` (the swim)
// share: the waypoint->support-cell translation, the world's probes through
// `CollisionResolver`, and the flat-direction helpers. Internal to the pair.
// -----------------------------------------------------------------------------

#include "src/client/mobs/vk_mob_steer.hpp"
#include "src/client/mobs/vk_mob_route.hpp"

#include "engine/collision_resolver.hpp"

#include <cmath>

namespace vk1 {
namespace detail {
namespace steer {

using farlands::Vec3;
using VoxelEngine::CollisionResolver;
using VoxelEngine::ChunkMap;

// The probes never write the map; the resolver's pointer is non-const only
// because its writers live elsewhere.
[[nodiscard]] inline CollisionResolver resolver_for(const ChunkMap& map) {
    return CollisionResolver(const_cast<ChunkMap*>(&map));
}

// The probe is the BODY's own box, not a fixed player's: a zombie stands 2.0
// tall and a 1.8 probe is blind to whatever its head clips -- the sim resolves
// with `body_size()`, so the probes must ask with the same height or a wall at
// head level reads as open air and the body presses it forever.
[[nodiscard]] inline Vec3 probe_box(float body_h) {
    return Vec3{static_cast<float>(kProbeBodyWidth), body_h,
                static_cast<float>(kProbeBodyWidth)};
}

// A route waypoint is a FEET position (cells_to_waypoints): x/z the support
// cell's centre, y the support block's top. The game's route_ cell is the
// support block itself, so cell.y + 1.0 -- its standing height -- is w.y.
[[nodiscard]] inline int32_t cell_x(const Vec3& w) {
    return static_cast<int32_t>(std::floor(w.x));
}
[[nodiscard]] inline int32_t cell_z(const Vec3& w) {
    return static_cast<int32_t>(std::floor(w.z));
}
[[nodiscard]] inline int32_t support_y(const Vec3& w) {
    return static_cast<int32_t>(std::floor(w.y)) - 1;
}

[[nodiscard]] inline float flat_gap(const Vec3& w, const Vec3& feet) {
    return std::hypot(w.x - feet.x, w.z - feet.z);
}

[[nodiscard]] inline Vec3 flat_dir(const Vec3& w, const Vec3& feet) {
    const float gap = flat_gap(w, feet);
    if (gap < 1e-6f) return Vec3{};
    return Vec3{(w.x - feet.x) / gap, 0.0f, (w.z - feet.z) / gap};
}

[[nodiscard]] inline Vec3 flat_toward(const Vec3& target, const Vec3& feet) {
    const float dx = target.x - feet.x;
    const float dz = target.z - feet.z;
    const float length = std::hypot(dx, dz);
    if (length < 1e-6f) return Vec3{};
    return Vec3{dx / length, 0.0f, dz / length};
}

[[nodiscard]] inline bool zero(const Vec3& v) {
    return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f;
}

// --- The world's questions (`goblin_ground.cpp`) ---------------------------------------------

// Solid under the waypoint's own column: the support block it stands on.
[[nodiscard]] inline bool has_floor_under(const Vec3& w, const CollisionResolver& r) {
    return r.is_solid_at(cell_x(w), support_y(w), cell_z(w));
}

// Solid under the BODY's feet in the waypoint's column.
[[nodiscard]] inline bool has_floor(const Vec3& w, const Vec3& feet,
                                    const CollisionResolver& r) {
    return r.is_solid_at(cell_x(w), static_cast<int32_t>(std::floor(feet.y)) - 1,
                         cell_z(w));
}

[[nodiscard]] inline bool wet_cell(const Vec3& w, const CollisionResolver& r) {
    return r.is_liquid_at(cell_x(w), support_y(w), cell_z(w));
}

// A STEP UP: the waypoint's support block is at the feet's own level, so its
// standing height is one block above them.
[[nodiscard]] inline bool steps_up(const Vec3& w, const Vec3& feet) {
    return support_y(w) == static_cast<int32_t>(std::floor(feet.y));
}

// A move the plan made on purpose: its standing height more than half a block
// below the feet, so walking off its lip is what it means.
[[nodiscard]] inline bool steps_down(const Vec3& w, const Vec3& feet) {
    return static_cast<double>(w.y) < static_cast<double>(feet.y) - 0.5;
}

// Whether the next route cell is a HOP: two columns over on one axis and level
// on the other, and not a fall (`_hop_ahead`).
[[nodiscard]] inline bool hop_ahead(const Vec3& w, const Vec3& feet) {
    if (static_cast<double>(w.y) < static_cast<double>(feet.y) - 1.0) return false;
    const int32_t dx =
        std::abs(cell_x(w) - static_cast<int32_t>(std::floor(feet.x)));
    const int32_t dz =
        std::abs(cell_z(w) - static_cast<int32_t>(std::floor(feet.z)));
    return (dx == 2 && dz == 0) || (dx == 0 && dz == 2);
}

// The route's next cell is at this body's level (`_route_level_ok`): a plan
// whose next waypoint is not cannot be walked. A DROP up to the slack is a move
// the planner makes (`max_drop`); a RISE is at most one block (`max_rise`), so the
// test is not symmetric -- a waypoint blocks above the feet is never a legal next
// cell, and reading it as level is how a body that fell off its route stood under
// the waypoint it could not reach, still walking at it.
[[nodiscard]] inline bool level_ok(const Vec3& w, const Vec3& feet) {
    const double rise = static_cast<double>(w.y) - static_cast<double>(feet.y);
    return rise <= kRouteRiseSlack && rise >= -kRouteLevelSlack;
}

// The body's own box no longer fits at the waypoint: a block was placed on the route
// after the plan was made. Such a route cannot be walked, and sliding round the new
// block is how a body walks off the ledge it stood on instead of asking again.
[[nodiscard]] inline bool waypoint_occupied(const Vec3& w, const Vec3& body_size,
                                            const CollisionResolver& r) {
    const farlands::Aabb box{
        Vec3{w.x - body_size.x * 0.5f, w.y, w.z - body_size.z * 0.5f},
        Vec3{body_size.x, body_size.y, body_size.z}};
    return r.is_aabb_solid(box);
}

// A half pace with something solid in it (`blocked`): the probe box is the
// player's, not the goblin's shorter one.
[[nodiscard]] inline bool blocked(const Vec3& dir, const Vec3& feet, double reach,
                                  float body_h, const CollisionResolver& r) {
    const Vec3 motion{dir.x * static_cast<float>(reach), 0.0f,
                      dir.z * static_cast<float>(reach)};
    const CollisionResolver::CollisionResult res =
        r.resolve(feet, motion, probe_box(body_h));
    return res.collided_x || res.collided_z;
}

// Can it step up onto whatever is in front? The same box asked one block up.
[[nodiscard]] inline bool climbable(const Vec3& dir, const Vec3& feet, float body_h,
                                    const CollisionResolver& r) {
    const Vec3 up{feet.x, feet.y + 1.0f, feet.z};
    const Vec3 motion{dir.x * static_cast<float>(kStepProbe), 0.0f,
                      dir.z * static_cast<float>(kStepProbe)};
    const CollisionResolver::CollisionResult res =
        r.resolve(up, motion, probe_box(body_h));
    return !(res.collided_x || res.collided_z);
}

// Would the body still be STANDING a reach that way? A slide walks along ground,
// so a reach that walks off a drop is a fall, not a way round the corner.
[[nodiscard]] inline bool stands_after(const Vec3& dir, const Vec3& feet, double reach,
                                       float body_h, const CollisionResolver& r) {
    const Vec3 ahead{feet.x + dir.x * static_cast<float>(reach), feet.y,
                     feet.z + dir.z * static_cast<float>(reach)};
    const CollisionResolver::CollisionResult res =
        r.resolve(ahead, Vec3{0.0f, -static_cast<float>(kFallProbe), 0.0f},
                  probe_box(body_h));
    return res.on_floor;
}

// The standable cell in one column, scanning from above the body down (`_stand_over`):
// empty and not liquid in the feet cell, not liquid over the head, solid underneath.
// The run-away's aim uses it to land on ground rather than inside a hill. ZERO = none.
[[nodiscard]] inline Vec3 stand_over(int32_t x, int32_t z, double feet_y,
                                     const CollisionResolver& r) {
    const int32_t start = static_cast<int32_t>(feet_y) + static_cast<int32_t>(kStrollUp) + 4;
    const int32_t stop = static_cast<int32_t>(feet_y) - static_cast<int32_t>(kFleeScanDown);
    for (int32_t ly = start; ly > stop; --ly) {
        if (r.is_solid_at(x, ly, z) || r.is_liquid_at(x, ly, z)) continue;
        if (r.is_liquid_at(x, ly + 1, z)) continue;
        if (!r.is_solid_at(x, ly - 1, z)) continue;
        return Vec3{static_cast<float>(x) + 0.5f, static_cast<float>(ly),
                    static_cast<float>(z) + 0.5f};
    }
    return Vec3{};
}

// The swim's half, in vk_mob_steer_swim.cpp.
void swim_route(MobBody& body, const Vec3& feet, const CollisionResolver& r,
                const SteerContext* ctx);

// The stuck clock's own report (`route_clocks` calls it once per re-plan): the
// head the gap will not close on, the wish and speed the walk is producing, and
// the probes it asks -- so "not getting closer" says whether the body is pressing
// a wall, sliding a pocket or barely creeping. No-op with no route cell left.
void stuck_report(const MobBody& body, const ChunkMap& map, const Vec3& feet);

} // namespace steer
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOB_STEER_INTERNAL_HPP
