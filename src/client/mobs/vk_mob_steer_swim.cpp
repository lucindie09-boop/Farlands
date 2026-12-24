// V1's mob steering, swim half: `goblin_move.cpp`'s `_swim`/`_swim_along`/
// `_lip_clock` and `goblin_ground.cpp`'s `water_top`/`shore_from`/`dry_stand`/
// `_swim_surface`, onto V1's body. The walk's half and the shared probes are
// vk_mob_steer.cpp / vk_mob_steer_internal.hpp.

#include "src/client/mobs/vk_mob_steer_internal.hpp"

#include "src/client/mobs/vk_mob_body.hpp"
#include "src/client/mobs/vk_nav_trace.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace steer {
namespace {

// The water's own surface over the body's column: the top of the highest liquid
// block at or below the feet, which is the level a swimmer rides.
double swim_surface(const Vec3& feet, const CollisionResolver& r) {
    const int32_t x = static_cast<int32_t>(std::floor(feet.x));
    const int32_t z = static_cast<int32_t>(std::floor(feet.z));
    const int32_t start = static_cast<int32_t>(std::floor(feet.y));
    for (int32_t y = start; y > start - 4; --y) {
        if (r.is_liquid_at(x, y, z)) return static_cast<double>(y) + 1.0;
    }
    return static_cast<double>(feet.y);
}

// The top of the liquid the body is floating in, as a feet height: the cells
// above its own feet are scanned up while they are liquid.
double water_top(const Vec3& feet, const CollisionResolver& r) {
    const int32_t x = static_cast<int32_t>(std::floor(feet.x));
    const int32_t z = static_cast<int32_t>(std::floor(feet.z));
    int32_t y = static_cast<int32_t>(std::floor(feet.y));
    const int32_t limit = y + 3;
    double top = feet.y;
    while (y <= limit && r.is_liquid_at(x, y, z)) {
        top = static_cast<double>(y) + 1.0;
        ++y;
    }
    return std::max(top, static_cast<double>(feet.y));
}

// The feet cell of a column it could stand on and be dry in, on one of three
// levels around the hint; a stand above the water's own top is refused: that is
// the one climb the swim cannot make.
Vec3 dry_stand(int32_t x, int32_t cy, int32_t z, double top, const CollisionResolver& r) {
    const int32_t levels[3] = {cy, cy + 1, cy - 1};
    for (const int32_t ly : levels) {
        if (static_cast<double>(ly) > top + 0.01) continue;
        if (r.is_solid_at(x, ly, z) || r.is_liquid_at(x, ly, z)) continue;
        if (r.is_liquid_at(x, ly + 1, z)) continue;
        if (!r.is_solid_at(x, ly - 1, z)) continue;
        return Vec3{static_cast<float>(x), static_cast<float>(ly),
                    static_cast<float>(z)};
    }
    return Vec3{};
}

// The nearest column of dry, standable ground around the body, or ZERO. It rings
// out from the body's own column so a body at a pond's edge swims the short way,
// and only a shore at or below the water's own TOP counts.
Vec3 shore_from(const Vec3& feet, const CollisionResolver& r) {
    const int32_t cx = static_cast<int32_t>(std::floor(feet.x));
    const int32_t cy = static_cast<int32_t>(std::floor(feet.y));
    const int32_t cz = static_cast<int32_t>(std::floor(feet.z));
    const double top = water_top(feet, r);
    for (int32_t radius = 1; radius <= kShoreReach; ++radius) {
        for (int32_t dz = -radius; dz <= radius; ++dz) {
            for (int32_t dx = -radius; dx <= radius; ++dx) {
                // The ring, not the square: a column found last round is not looked for again.
                if (std::max(std::abs(dx), std::abs(dz)) != radius) continue;
                const Vec3 stand = dry_stand(cx + dx, cy, cz + dz, top, r);
                if (!zero(stand)) return stand;
            }
        }
    }
    return Vec3{};
}

// Follows the route while swimming (`_swim_along`): a wet cell is arrived when
// the body is over it; a dry cell above the body is not arrived -- it is a lip
// to climb.
bool swim_along(MobBody& body, const Vec3& feet, const CollisionResolver& r) {
    const bool had = !body.route.empty();
    while (body.route_at < body.route.size()) {
        const Vec3& w = body.route[body.route_at];
        if (flat_gap(w, feet) < kArriveDistance &&
            (wet_cell(w, r) || static_cast<double>(feet.y) >=
                                     static_cast<double>(w.y) - kArriveHeight)) {
            ++body.route_at;
            continue;
        }
        break;
    }
    if (body.route_at >= body.route.size()) {
        if (had) {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "route swum out (%zu cells)",
                          body.route.size());
            nav_trace::say(buf);
            body.route.clear();
            body.route_at = 0;
            body.idle_ticks = 0;
        }
        return false;
    }
    const Vec3 dir = flat_dir(body.route[body.route_at], feet);
    if (zero(dir)) return false;
    body.wish = dir;
    return true;
}

// A route whose next cell is DRY and above the body is a climb, and a climb out
// of the water is the one move the swim's lift makes for it (`_lip_clock`).
void lip_clock(MobBody& body, const Vec3& feet, const CollisionResolver& r) {
    if (body.route_at >= body.route.size()) {
        body.lip_ticks = 0;
        return;
    }
    const Vec3& w = body.route[body.route_at];
    if (wet_cell(w, r) || static_cast<double>(w.y) <= swim_surface(feet, r)) {
        body.lip_ticks = 0;
        return;
    }
    ++body.lip_ticks;
    if (body.lip_ticks < kLipGiveUpTicks) return;
    body.lip_ticks = 0;
    route_drop_traced(body, "pressed at a lip above the water line", feet);
    // The route goes with the give-up: asking again from the same cell comes back
    // the same way; with no route the swim falls through to the shore it CAN reach.
    abandon_route(body);
    if (!body.has_target) {
        body.has_planned_goal = false;
        body.has_route_goal = false;
    } else {
        body.replan_pending = false;
    }
}

} // namespace

// Water next, and before anything the planner has to say about it (`_swim`): the
// stroke is the caller's; here is the heading, the route and the way back to
// the ground.
void swim_route(MobBody& body, const Vec3& feet, const CollisionResolver& r,
                const SteerContext* ctx) {
    // Every clock that measures WALKING is meaningless in water: the body is not
    // on the ground, so the stuck and blocked clocks would count every tick.
    body.blocked_ticks = 0;
    body.giveup.stalled_ticks = 0;
    body.giveup.best_gap = 0.0f;
    // A target standing IN the water is swum at directly: a route to it has no
    // ending worth walking, because the goal's ring anchors on DRY ground.
    if (ctx != nullptr && ctx->wet_target && ctx->closing && ctx->enemy_at != nullptr) {
        body.wish = flat_toward(*ctx->enemy_at, feet);
        return;
    }
    // A route first, and the shore only when there is none.
    if (swim_along(body, feet, r)) {
        lip_clock(body, feet, r);
        return;
    }
    body.lip_ticks = 0;
    // No route at all: a goal it can still swim at (the plan has not come back).
    if (ctx != nullptr && ctx->closing && ctx->enemy_at != nullptr) {
        body.wish = flat_toward(*ctx->enemy_at, feet);
        return;
    }
    if (--body.shore_ticks <= 0 || zero(body.shore_cell)) {
        body.shore_cell = shore_from(feet, r);
        body.shore_ticks = kShoreRescanTicks;
    }
    if (!zero(body.shore_cell)) {
        const float sx = body.shore_cell.x + 0.5f - feet.x;
        const float sz = body.shore_cell.z + 0.5f - feet.z;
        if (sx * sx + sz * sz < 0.04f) {
            // At the column it picked and still wet (a rim one block up): keep the
            // stroke, and look again for a nearer one.
            body.shore_cell = Vec3{};
            body.shore_ticks = 0;
        } else {
            const float length = std::sqrt(sx * sx + sz * sz);
            body.wish = Vec3{sx / length, 0.0f, sz / length};
            return;
        }
    }
    // Nothing to steer at: a lake wider than SHORE_REACH with no plan is a float
    // in place, which is what the stroke the caller queued already does.
}

} // namespace steer
} // namespace detail
} // namespace vk1
