// V1's mob steering, walk half: see vk_mob_steer.hpp. This is `goblin_move.cpp`'s
// `_walk`/`hop_from_lip`/`slide_around`/`_rise_clock` and `goblin_ground.cpp`'s
// `_standing_cell`/`_abandon_route` onto V1's body. The swim's half is
// vk_mob_steer_swim.cpp; the shared probes are vk_mob_steer_internal.hpp.

#include "tools/vk/vk_mob_steer.hpp"
#include "tools/vk/vk_mob_steer_internal.hpp"

#include "tools/vk/vk_mob_body.hpp"
#include "tools/vk/vk_nav_trace.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace vk1 {
namespace detail {

using farlands::Vec3;
using VoxelEngine::CollisionResolver;

namespace steer {
namespace {

// How far the body still is from the near FACE of the cell it walks into, on the
// axis it is pressed on -- the step's own face.
double face_distance(const Vec3& dir, const Vec3& w, const Vec3& feet) {
    if (std::fabs(dir.x) >= std::fabs(dir.z)) {
        return std::fabs(static_cast<double>(cell_x(w)) + (dir.x > 0.0f ? 0.0 : 1.0) -
                         static_cast<double>(feet.x));
    }
    return std::fabs(static_cast<double>(cell_z(w)) + (dir.z > 0.0f ? 0.0 : 1.0) -
                     static_cast<double>(feet.z));
}

// How far the body still is from the near FACE of its own cell on the pressed axis.
double lip_distance(const Vec3& dir, const Vec3& feet) {
    if (std::fabs(dir.x) >= std::fabs(dir.z)) {
        return std::fabs(static_cast<double>(std::floor(feet.x)) + (dir.x > 0.0f ? 1.0 : 0.0) -
                         static_cast<double>(feet.x));
    }
    return std::fabs(static_cast<double>(std::floor(feet.z)) + (dir.z > 0.0f ? 1.0 : 0.0) -
                     static_cast<double>(feet.z));
}

// The clock on a rise the body is pressing or jumping at, and the give-up when
// it never gains it (`_rise_clock`): forty ticks at one cell with the gap
// barely moving is ten attempts at a wall, and the route's head is then refused
// so the same answer is not pressed at again.
bool rise_clock(MobBody& body, const Vec3& w, const Vec3& feet) {
    const uint64_t now = body.sim.get_tick_count();
    const float gap = flat_gap(w, feet);
    if (!body.has_rise_head || !(w == body.rise_head) || gap < body.rise_gap - 0.02) {
        body.rise_head = w;
        body.has_rise_head = true;
        body.rise_gap = gap;
        body.rise_ticks = now;
        return false;
    }
    if (now - body.rise_ticks < kRiseGiveUpTicks) return false;
    body.has_rise_head = false;
    body.refused_head = w;
    body.has_refused_head = true;
    body.refused_until = now + kRiseRefusalTicks;
    route_drop_traced(body, "pressed at a rise it cannot climb", feet);
    // The route goes, like the swim's lip: asking again from the same cell is
    // the same answer.
    abandon_route(body);
    body.lip_ticks = 0;
    if (!body.has_target) {
        body.has_planned_goal = false;
        body.has_route_goal = false;
    } else {
        body.replan_pending = false;
    }
    return true;
}

// Whether the next route cell is a HOP: two columns over on one axis and level
// on the other, and not a fall (`_hop_ahead`).
bool hop_ahead(const Vec3& w, const Vec3& feet) {
    if (static_cast<double>(w.y) < static_cast<double>(feet.y) - 1.0) return false;
    const int32_t dx =
        std::abs(cell_x(w) - static_cast<int32_t>(std::floor(feet.x)));
    const int32_t dz =
        std::abs(cell_z(w) - static_cast<int32_t>(std::floor(feet.z)));
    return (dx == 2 && dz == 0) || (dx == 0 && dz == 2);
}

// Take the hop, or refuse it (`hop_from_lip`): the jump is pressed inside the
// window the arc was measured in; a body arriving too slowly backs off for a
// run-up, a few times, or gives up on the route.
void hop_from_lip(MobBody& body, const Vec3& dir, const Vec3& feet, const Vec3& w,
                  const CollisionResolver& r) {
    const double lead = lip_distance(dir, feet);
    const Vec3 vel = body.sim.get_velocity();
    const double reach = std::hypot(static_cast<double>(vel.x), static_cast<double>(vel.z));
    if (reach >= kHopMinSpeed && lead <= kHopLeadTicks * reach) {
        body.jump_pressed = true;
        body.blocked_ticks = 0;
        return;
    }
    if (lead <= kHopLeadTicks * kHopMinSpeed && reach < kHopMinSpeed) {
        const Vec3 back{-dir.x, 0.0f, -dir.z};
        if (stands_after(back, feet, kStepProbe, r) &&
            (!body.has_runup_cell || !(body.runup_cell == w) ||
             body.runups_used < kHopRunupLimit)) {
            if (!body.has_runup_cell || !(body.runup_cell == w)) {
                body.runup_cell = w;
                body.has_runup_cell = true;
                body.runups_used = 0;
            }
            ++body.runups_used;
            body.runup_dir = back;
            body.runup_ticks = kRunupTicks;
            body.wish = back;
            body.blocked_ticks = 0;
            return;
        }
        body.wish = Vec3{};
        ++body.blocked_ticks;
        if (body.blocked_ticks >= kReplanAfterBlockedTicks) {
            body.giveup.last_reason =
                body.has_runup_cell && body.runup_cell == w
                    ? "a hop it cannot so much as take"
                    : "a hop with no run-up behind it";
            body.replan_pending = true;
        }
        return;
    }
    // Still walking up to it, or already too slow to take it: nothing to press yet.
    body.blocked_ticks = 0;
}

// Walk a blocked DIAGONAL by PRESSING it (`slide_around`): the wish keeps both
// components with the free axis larger, so the resolver takes the tick the sim
// can take. A corner that also rises is a jump as well as a press.
bool slide_around(MobBody& body, const Vec3& dir, const Vec3& feet, const Vec3& w,
                  const CollisionResolver& r) {
    if (std::fabs(dir.x) <= 0.05f || std::fabs(dir.z) <= 0.05f) return false;
    const Vec3 halves[2] = {Vec3{dir.x, 0.0f, 0.0f}, Vec3{0.0f, 0.0f, dir.z}};
    Vec3 walls[2];
    int32_t wall_count = 0;
    for (const Vec3& half : halves) {
        const Vec3 step = half.normalized();
        if (blocked(step, feet, kStepProbe, r)) walls[wall_count++] = step;
    }
    for (const Vec3& half : halves) {
        const Vec3 step = half.normalized();
        if (blocked(step, feet, kStepProbe, r)) continue;
        const bool rise =
            wall_count == 1 && steps_up(w, feet) && has_floor_under(w, r);
        if (!stands_after(step, feet, kStepProbe, r) && !rise &&
            !(wall_count == 1 && has_floor(w, feet, r))) {
            continue;
        }
        Vec3 wish = step;
        if (wall_count == 1) {
            wish = (step + walls[0] * static_cast<float>(kCornerPress)).normalized();
        }
        body.wish = wish;
        body.blocked_ticks = 0;
        if (rise && face_distance(dir, w, feet) <= kCornerJumpLead) {
            if (rise_clock(body, w, feet)) return true;
            body.jump_pressed = true;
            body.leap_target = w;
            body.has_leap_target = true;
            const Vec3 vel = body.sim.get_velocity();
            const double speed =
                std::hypot(static_cast<double>(vel.x), static_cast<double>(vel.z));
            char buf[224];
            std::snprintf(buf, sizeof(buf),
                          "LEAP face=%.2f speed=%.3f target=(%.2f, %.2f, %.2f) wish=(%.2f, %.2f)",
                          face_distance(dir, w, feet), speed,
                          static_cast<double>(w.x), static_cast<double>(w.y),
                          static_cast<double>(w.z), static_cast<double>(body.wish.x),
                          static_cast<double>(body.wish.z));
            nav_trace::say(buf);
        }
        return true;
    }
    return false;
}

// This tick's wish from the route (`_walk`): the arrival test, then the moves a
// blocked or rising next cell asks for, in the script's order.
void walk_route(MobBody& body, const Vec3& feet, const CollisionResolver& r) {
    const bool grounded = body.sim.is_on_floor();
    // A corner jump's landing, said once: the arc either carried the body onto the cell it
    // was aimed at or it did not, and the trace keeps the answer (`_walk`'s LEAP lines).
    if (body.has_leap_target && grounded) {
        const Vec3 landed_on{std::floor(feet.x), std::floor(feet.y) - 1.0f,
                             std::floor(feet.z)};
        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      "LEAP landed on=(%.0f, %.0f, %.0f) target=(%.2f, %.2f, %.2f) %s at=(%.2f, %.2f, %.2f)",
                      static_cast<double>(landed_on.x), static_cast<double>(landed_on.y),
                      static_cast<double>(landed_on.z),
                      static_cast<double>(body.leap_target.x),
                      static_cast<double>(body.leap_target.y),
                      static_cast<double>(body.leap_target.z),
                      flat_gap(body.leap_target, feet) < 1.0f ? "ON IT" : "MISSED",
                      static_cast<double>(feet.x), static_cast<double>(feet.y),
                      static_cast<double>(feet.z));
        nav_trace::say(buf);
        body.has_leap_target = false;
    }
    // Reached means horizontally there AND at its level, and STANDING on it.
    bool advanced = false;
    while (body.route_at < body.route.size() && grounded) {
        const Vec3& w = body.route[body.route_at];
        if (flat_gap(w, feet) < kArriveDistance &&
            static_cast<double>(feet.y) >= static_cast<double>(w.y) - kArriveHeight) {
            ++body.route_at;
            advanced = true;
            continue;
        }
        break;
    }
    if (advanced) {
        body.has_runup_cell = false;
        body.runups_used = 0;
        body.giveup.best_gap = 0.0f;
        body.giveup.stalled_ticks = 0;
    }
    if (body.route_at >= body.route.size()) {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "route walked out (%zu cells, %d jumps)",
                      body.route.size(), body.jumps);
        nav_trace::say(buf);
        abandon_route(body);
        body.idle_ticks = 0;
        return;
    }
    const Vec3& w = body.route[body.route_at];
    const Vec3 dir = flat_dir(w, feet);
    body.wish = dir;
    // A run-up in progress: the walk backs off to gather the speed the hop needs.
    if (body.runup_ticks > 0) {
        --body.runup_ticks;
        body.wish = body.runup_dir;
        return;
    }
    // A half pace with no floor under it is a fall, unless the ROUTE is stepping down.
    const bool off_lip = grounded && !steps_down(w, feet) &&
                         !stands_after(dir, feet, kStepProbe, r);
    if (grounded && hop_ahead(w, feet)) {
        hop_from_lip(body, dir, feet, w, r);
    } else if (grounded && (blocked(dir, feet, kStepProbe, r) || off_lip)) {
        if (off_lip && !steps_up(w, feet) && has_floor_under(w, r)) {
            hop_from_lip(body, dir, feet, w, r);
        } else if (climbable(dir, feet, r) &&
                   static_cast<double>(w.y) > static_cast<double>(feet.y) + kClimbRise) {
            if (rise_clock(body, w, feet)) return;
            body.jump_pressed = true;
        } else if (!slide_around(body, dir, feet, w, r)) {
            // Counted only while it is NOT getting closer: pressing a corner and
            // sliding along its face shrinks the gap every tick.
            if (body.giveup.best_gap <= 0.0f ||
                flat_gap(w, feet) > body.giveup.best_gap + 0.02) {
                ++body.blocked_ticks;
            }
            if (body.blocked_ticks >= kReplanAfterBlockedTicks) {
                body.giveup.last_reason = "blocked by something it cannot climb";
                body.replan_pending = true;
            }
        }
    } else {
        body.blocked_ticks = 0;
    }
}

} // namespace
} // namespace steer

farlands::Vec3 standing_cell(const VoxelEngine::ChunkMap& map,
                             const farlands::Vec3& feet) {
    const CollisionResolver r = steer::resolver_for(map);
    const Vec3 own{std::floor(feet.x), feet.y, std::floor(feet.z)};
    const auto has_floor_col = [&](const Vec3& c) {
        return r.is_solid_at(static_cast<int32_t>(c.x),
                             static_cast<int32_t>(std::floor(feet.y)) - 1,
                             static_cast<int32_t>(c.z));
    };
    if (has_floor_col(own)) return own;
    Vec3 best = own;
    double best_distance = std::numeric_limits<double>::infinity();
    for (int32_t dx = -1; dx <= 1; ++dx) {
        for (int32_t dz = -1; dz <= 1; ++dz) {
            if (dx == 0 && dz == 0) continue;
            const Vec3 cell{own.x + static_cast<float>(dx), feet.y,
                            own.z + static_cast<float>(dz)};
            if (!has_floor_col(cell)) continue;
            const double distance = std::sqrt(
                std::pow(static_cast<double>(cell.x) + 0.5 - feet.x, 2.0) +
                std::pow(static_cast<double>(cell.z) + 0.5 - feet.z, 2.0));
            if (distance < best_distance) {
                best_distance = distance;
                best = cell;
            }
        }
    }
    return best;
}

void route_drop_traced(MobBody& body, const char* reason, const farlands::Vec3& feet) {
    body.giveup.last_reason = reason;
    nav_trace::route_dropped(reason, feet,
                             static_cast<int32_t>(body.route.size() - body.route_at));
}

void abandon_route(MobBody& body) {
    body.wish = Vec3{};
    body.runup_ticks = 0;
    body.route.clear();
    body.route_at = 0;
    body.giveup.best_gap = 0.0f;
    body.giveup.stalled_ticks = 0;
    body.lip_ticks = 0;
    body.has_rise_head = false;
    body.route_job = 0;
    body.route_role = "";
    body.route_trace_job = 0;
    body.has_route_from = false;
}

void steer_route(MobBody& body, const VoxelEngine::ChunkMap& map,
                 const farlands::Vec3& feet, const SteerContext* ctx) {
    const CollisionResolver r = steer::resolver_for(map);
    if (body.sim.is_in_water()) {
        steer::swim_route(body, feet, r, ctx);
        return;
    }
    steer::walk_route(body, feet, r);
}

} // namespace detail
} // namespace vk1
