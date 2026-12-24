#include "godot_bindings/goblin.hpp"

#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

#include "godot_bindings/goblin_config.hpp"
#include "godot_bindings/goblin_internal.hpp"
#include "godot_bindings/nav_route_cache.hpp"

using namespace godot;
using namespace goblin_cfg;

// Steering: claiming a finished route, walking it, and the four moves a route asks for that a plain
// "wish at the next cell" gets wrong -- the hop across a gap, the corner cut, the climb's press, and
// the swim. The order inside each is the script's, because the order is what decides which branch a
// tick takes when two of them are true.

void Goblin::_steer() {
    wish_ = Vector3(0, 0, 0);
    // `movement` is a CAPABILITY, not an opinion: a body the axis says does not move
    // (a stationary sentinel) decides like any other and moves nowhere, and every
    // branch below -- the swim, the last pace, the route -- is one it never takes.
    // This is the only place a wish is made, so one guard covers all of them. The
    // plan it may have asked for is still CLAIMED first: `_job` parked under a plan
    // nothing takes keeps the expiry clock as its only way out, and a stationary mob
    // that fights at range has to be able to ask again.
    if (!behavior_.moves()) {
        if (job_ != 0) {
            NavRouteCache::poll(chunks_);
            const Dictionary finished = NavRouteCache::take(job_);
            if (!finished.is_empty()) _take_route(finished);
        }
        _abandon_route();
        return;
    }
    // A finished plan is claimed HERE, before the water branch. The swim is answered first and it
    // returns, so a body in water that polled later never did: `_job` stayed set for the session and
    // a re-plan waits for `_job == 0`, so nothing was ever asked again either.
    if (job_ != 0) {
        NavRouteCache::poll(chunks_);
        const Dictionary result = NavRouteCache::take(job_);
        if (!result.is_empty()) _take_route(result);
    }
    // Water next, and before anything the planner has to say about it: a route through it is legal,
    // but it is walked by the swim and not by `_walk`.
    if (sim_.valid() && sim_.is_in_water()) {
        _swim(tick_feet());
        return;
    }
    // The last pace before a blow is not a route: the thing it wants is right there, so it walks at
    // it and stops at CHASE_STOP rather than at the edge of its own arm.
    if (closing_ && enemy() != nullptr) {
        // Away from it when it is a run-away, at it when it is the last pace before a blow: one
        // steer, mirrored.
        const Vector3 feet_now = tick_feet();
        const Vector3 at = enemy()->get_global_position();
        step_at(feet_now, fleeing_ ? feet_now * 2.0f - at : at);
        return;
    }
    if (!route_.empty()) {
        _walk();
        return;
    }
    // Nothing to do. Whether it WANTS somewhere to be is the roll in `_advance_ticks`' business.
}

// Getting through water: the stroke, the heading, and the way back to the ground.
//
// The planner crosses water now, so a route through a pond is walked exactly like any other -- with
// one difference: a swimmer is never ON the ground, so `_walk`'s own arrival test (which wants the
// feet standing on the cell) would never advance. That is `_swim_along`. What the planner still
// cannot do is get a body OUT of water it was dropped into with nowhere planned, so the body also
// has its own answer: float and paddle at the nearest dry column it can find.
void Goblin::_swim(const Vector3& feet) {
    // In water the jump control IS the stroke, so one stroke a tick is the paddle.
    jump_ = true;
    strokes_ += 1;
    // Every clock that measures WALKING is meaningless in water: the body is not on the ground, so
    // the stuck clock would count every tick and drop a route it never walked.
    blocked_ticks_ = 0;
    stuck_ticks_ = 0;
    closest_ = kInf;
    Node3D* e = enemy();
    // A target standing IN the water is swum at directly: a route to it has no ending worth walking,
    // because the goal's ring anchors on DRY ground and the plan stops on the bank.
    if (wet_target_ && closing_ && e != nullptr) {
        step_at(feet, e->get_global_position());
        return;
    }
    // A route first, and the shore only when there is none.
    if (_swim_along(feet)) {
        _lip_clock(feet);
        return;
    }
    lip_ticks_ = 0;
    // No route at all: a goal it can still swim at (the plan has not come back, or there is none).
    if (closing_ && e != nullptr) {
        step_at(feet, e->get_global_position());
        return;
    }
    shore_ticks_ -= 1;
    if (shore_ticks_ <= 0 || shore_cell_ == Vector3(0, 0, 0)) {
        shore_cell_ = shore_from(feet);
        shore_ticks_ = kShoreRescanTicks;
    }
    if (shore_cell_ != Vector3(0, 0, 0)) {
        const Vector3 to(shore_cell_.x + 0.5f - feet.x, 0.0f, shore_cell_.z + 0.5f - feet.z);
        if (to.length_squared() < 0.04f) {
            // At the column it picked and still wet (a rim one block up, whose face is being
            // climbed): keep the stroke, and look again for a nearer one.
            shore_cell_ = Vector3(0, 0, 0);
            shore_ticks_ = 0;
        } else {
            wish_ = to.normalized();
            yaw_target_ = goblin::yaw_of(wish_);
            return;
        }
    }
    // Nothing to steer at: a lake wider than SHORE_REACH with no plan is a float in place, which is
    // what the stroke above already does.
}

// Follows the route while swimming. True when a cell of it is being steered at.
//
// A WET cell is arrived when the body is over it: the planner put every wet node at the water's own
// surface and a swimmer bobs at that surface rather than standing on it. A DRY cell above the body
// is not arrived, and that is the difference that matters: it is a lip to climb.
bool Goblin::_swim_along(const Vector3& feet) {
    while (next_ < static_cast<int32_t>(route_.size()) &&
           flat(route_[static_cast<size_t>(next_)], feet).length() < kArriveDistance &&
           (wet_cell(route_[static_cast<size_t>(next_)]) ||
            static_cast<double>(feet.y) >=
                static_cast<double>(route_[static_cast<size_t>(next_)].y) + 1.0 - kArriveHeight)) {
        next_ += 1;
    }
    if (next_ >= static_cast<int32_t>(route_.size())) {
        if (!route_.empty()) stop_walking();
        return false;
    }
    Vector3 dir = flat(route_[static_cast<size_t>(next_)], feet);
    if (dir.length_squared() < 1e-6f) return false;
    dir = dir.normalized();
    wish_ = dir;
    yaw_target_ = goblin::yaw_of(dir);
    return true;
}

// The water's own surface over the body's column: the top of the highest liquid block at or below
// the feet, which is the level a swimmer rides. Taken from the WORLD rather than from the feet, and
// that is the whole point: the feet are what bobs.
double Goblin::_swim_surface(const Vector3& feet) {
    if (!sim_.valid()) return feet.y;
    const int32_t x = goblin::floori(feet.x);
    const int32_t z = goblin::floori(feet.z);
    const int32_t start = goblin::floori(feet.y);
    for (int32_t y = start; y > start - 4; --y) {
        if (sim_.is_liquid_at(x, y, z)) return static_cast<double>(y) + 1.0;
    }
    return feet.y;
}

// A route whose next cell is DRY and above the body is a climb, and a climb out of the water is the
// one move the swim's lift makes for it -- so it is also the one place a route can ask for something
// the body cannot do: a lip above the water's own top. Counted against the WATER LINE, not the feet,
// because the feet bob.
void Goblin::_lip_clock(const Vector3& feet) {
    if (next_ >= static_cast<int32_t>(route_.size())) {
        lip_ticks_ = 0;
        return;
    }
    const Vector3 cell = route_[static_cast<size_t>(next_)];
    if (wet_cell(cell) || static_cast<double>(cell.y) + 1.0 <= _swim_surface(feet)) {
        lip_ticks_ = 0;
        return;
    }
    lip_ticks_ += 1;
    if (lip_ticks_ >= kLipGiveUpTicks) {
        lip_ticks_ = 0;
        replan_reason_ = "pressed at a lip above the water line";
        // The route goes with the give-up: asking again from the same cell comes back the same way.
        // With no route the swim falls through to the shore it CAN reach.
        trace_route_dropped();
        _abandon_route();
        if (enemy() == nullptr) {
            goal_ = Vector3(0, 0, 0);
            planned_goal_ = Vector3(0, 0, 0);
            planned_from_ = goblin::inf();
        } else {
            needs_replan_ = false;
        }
    }
}

// This frame's wish, from the next waypoint the route has not been crossed at.
void Goblin::_walk() {
    // A body with no sim cannot walk: `_walk` is bound and probes drive it directly, so the same
    // null `MobBody` that crashed the old typed field must stop here rather than reach a forwarder.
    if (!sim_.valid()) return;
    const Vector3 feet = tick_feet();
    if (!goblin::is_inf(leap_target_) && sim_.is_on_ground()) {
        const Vector3 landed_on(std::floor(feet.x), std::floor(feet.y) - 1.0f, std::floor(feet.z));
        trace_say(String("LEAP landed on=") + UtilityFunctions::str(landed_on) + " target=" +
                  UtilityFunctions::str(leap_target_) +
                  (flat(leap_target_, feet).length() < 1.0f ? " ON IT" : " MISSED") + " at=(" +
                  String::num(static_cast<double>(feet.x), 2) + ", " +
                  String::num(static_cast<double>(feet.y), 2) + ", " +
                  String::num(static_cast<double>(feet.z), 2) + ")");
        leap_target_ = goblin::inf();
    }
    // The route's next cell has become solid since the plan was made (a block was placed on the
    // cell the body must stand in): hold still and re-plan instead of sliding round it, which is
    // how a body walks off the ledge it stands on.
    if (next_ < static_cast<int32_t>(route_.size())) {
        const Vector3& head = route_[static_cast<size_t>(next_)];
        if (sim_.is_solid_at(goblin::floori(head.x), goblin::floori(head.y) + 1,
                             goblin::floori(head.z))) {
            wish_ = Vector3(0, 0, 0);
            blocked_ticks_ += 1;
            if (blocked_ticks_ >= kReplanAfterBlockedTicks) {
                replan_reason_ = "the route's next cell is blocked";
                needs_replan_ = true;
            }
            return;
        }
    }
    const int32_t was = next_;
    // Reached means horizontally there AND at its level, and STANDING on it. A hop's far cell is
    // under half a block away horizontally from the middle of the arc, with the gap still under the
    // body, so an arrival test that ignores the floor ends the route in mid-air.
    while (next_ < static_cast<int32_t>(route_.size()) && sim_.is_on_ground() &&
           flat(route_[static_cast<size_t>(next_)], feet).length() < kArriveDistance &&
           static_cast<double>(feet.y) >=
               static_cast<double>(route_[static_cast<size_t>(next_)].y) + 1.0 - kArriveHeight) {
        next_ += 1;
    }
    if (next_ != was) {
        runup_cell_ = goblin::inf();
        runups_used_ = 0;
        closest_ = kInf;
        stuck_ticks_ = 0;
    }
    if (next_ >= static_cast<int32_t>(route_.size())) {
        trace_say(String("route walked out (") + String::num_int64(route_.size()) + " cells, " +
                  String::num_int64(jumps_) + " jumps)");
        stop_walking();
        return;
    }
    const Vector3 to = flat(route_[static_cast<size_t>(next_)], feet);
    const Vector3 dir = to.normalized();
    wish_ = dir;
    yaw_target_ = goblin::yaw_of(dir);
    // Walking, it looks where it is going: the look-around is for standing, and a head still turned
    // at whatever it was looking at half a minute ago reads as broken. A player it is watching keeps
    // the head, one it is fighting has it outright, and a loot errand keeps it too.
    if (!gazing_ && enemy() == nullptr && goblin::is_inf(loot_target_)) _pick_walk_look(dir);
    const bool grounded = sim_.is_on_ground();
    // A run-up in progress: the walk backs off to gather the speed the hop needs, and while it lasts
    // the wish is that backward line and nothing else.
    if (runup_ticks_ > 0) {
        runup_ticks_ -= 1;
        wish_ = runup_dir_;
        yaw_target_ = goblin::yaw_of(wish_);
        return;
    }
    // A half pace with no floor under it is a fall, unless the ROUTE is stepping down: the plan may
    // walk off a ledge on purpose, and nothing else may.
    const bool off_lip = grounded && !_steps_down(route_[static_cast<size_t>(next_)], feet) &&
                         !stands_after(dir, feet, kStepProbe);
    // A hop first: the next cell two columns over IS the planner's jump across a one-cell gap, and
    // there is nothing in a gap for the step probe below to be blocked by.
    if (grounded && _hop_ahead(route_[static_cast<size_t>(next_)], feet)) {
        hop_from_lip(dir, feet, route_[static_cast<size_t>(next_)]);
    } else if (grounded && (blocked(dir, feet, kStepProbe) || off_lip)) {
        // A LIP with a real block beyond it is a HOP: the route's cell is standable and the ground
        // between the body and it is deeper than a step down.
        if (off_lip && !steps_up(route_[static_cast<size_t>(next_)], feet) &&
            has_floor_under(route_[static_cast<size_t>(next_)])) {
            hop_from_lip(dir, feet, route_[static_cast<size_t>(next_)]);
        } else if (climbable(dir, feet) &&
                   static_cast<double>(route_[static_cast<size_t>(next_)].y) + 1.0 >
                       static_cast<double>(feet.y) + kClimbRise) {
            if (_rise_clock(feet, route_[static_cast<size_t>(next_)])) return;
            jump_ = true;
            jumps_ += 1;
        } else if (slide_around(dir, feet, route_[static_cast<size_t>(next_)])) {
            // A corner was walked by pressing it; nothing else to do this tick.
        } else {
            // ...counted only while it is NOT getting closer. Pressing a corner and sliding along its
            // face shrinks the gap every tick, and counting those frames dropped the route mid-cross.
            if (closest_ == kInf ||
                flat(route_[static_cast<size_t>(next_)], feet).length() > closest_ + 0.02) {
                blocked_ticks_ += 1;
            }
            if (blocked_ticks_ >= kReplanAfterBlockedTicks) {
                replan_reason_ = "blocked by something it cannot climb";
                needs_replan_ = true;
            }
        }
    } else {
        blocked_ticks_ = 0;
    }
}

// The clock on a rise the body is pressing or jumping at, and the give-up when it never gains it.
// Measured in SIM TICKS and against the GAP: a jump's arc is four ticks and a press that is working
// shrinks the gap, so forty ticks at one cell with the gap barely moving is ten attempts at a wall.
bool Goblin::_rise_clock(const Vector3& feet, const Vector3& cell) {
    if (!sim_.valid()) return false;
    const int32_t now = static_cast<int32_t>(sim_.get_tick_count());
    const double gap = flat(cell, feet).length();
    if (cell != rise_head_ || gap < rise_gap_ - 0.02) {
        rise_head_ = cell;
        rise_gap_ = gap;
        rise_ticks_ = now;
        return false;
    }
    if (now - rise_ticks_ < kRiseGiveUpTicks) return false;
    rise_head_ = goblin::inf();
    refused_head_ = cell;
    refused_until_ = now + kRiseRefusalTicks;
    replan_reason_ = "pressed at a rise it cannot climb";
    // The route goes, like the swim's lip: asking again from the same cell is the same answer.
    trace_route_dropped();
    _abandon_route();
    if (enemy() == nullptr) {
        goal_ = Vector3(0, 0, 0);
        planned_goal_ = Vector3(0, 0, 0);
        planned_from_ = goblin::inf();
    } else {
        needs_replan_ = false;
    }
    return true;
}

// Whether the next route cell is a HOP: two columns over on one axis and level on the other, and not
// a FALL. Route cells are one legal move apart, so a cell exactly two away is the planner's jump
// across a one-cell gap -- but the planner's hop may also DESCEND, and two columns three blocks down
// is the pit the route is aimed at, walked over the lip rather than launched at.
bool Goblin::_hop_ahead(const Vector3& cell, const Vector3& feet) {
    if (static_cast<double>(cell.y) + 1.0 < static_cast<double>(feet.y) - 1.0) return false;
    const int32_t dx = std::abs(static_cast<int32_t>(cell.x) - goblin::floori(feet.x));
    const int32_t dz = std::abs(static_cast<int32_t>(cell.z) - goblin::floori(feet.z));
    return (dx == 2 && dz == 0) || (dx == 0 && dz == 2);
}

// Take the hop, or refuse it. The jump is pressed when the lip is within a couple of ticks of the
// body's own travel, which is the window the arc was measured in; a body arriving too slowly to
// carry itself across does not step in -- it backs off for a run-up, or gives up on the route.
void Goblin::hop_from_lip(const Vector3& dir, const Vector3& feet, const Vector3& cell) {
    const double lead = lip_distance(dir, feet);
    const Vector3 vel = sim_.get_velocity();
    const double reach = Vector2(vel.x, vel.z).length();
    if (reach >= kHopMinSpeed && lead <= kHopLeadTicks * reach) {
        jump_ = true;
        jumps_ += 1;
        blocked_ticks_ = 0;
        return;
    }
    if (lead <= kHopLeadTicks * kHopMinSpeed && reach < kHopMinSpeed) {
        // AT the lip with nothing to carry it: pressing here can only fall in, and standing here
        // waiting for speed that this very branch holds at zero is a deadlock. Back off and take a
        // run-up, if there is ground behind it -- and only RUNUP_LIMIT times, or a hopeless hop is
        // backed off from and refused forever.
        if (stands_after(-dir, feet, kStepProbe) &&
            (runup_cell_ != cell || runups_used_ < kHopRunupLimit)) {
            if (runup_cell_ != cell) {
                runup_cell_ = cell;
                runups_used_ = 0;
            }
            runups_used_ += 1;
            runup_dir_ = -dir;
            runup_ticks_ = kRunupTicks;
            wish_ = runup_dir_;
            yaw_target_ = goblin::yaw_of(wish_);
            blocked_ticks_ = 0;
            return;
        }
        wish_ = Vector3(0, 0, 0);
        blocked_ticks_ += 1;
        if (blocked_ticks_ >= kReplanAfterBlockedTicks) {
            if (runup_cell_ == cell) {
                replan_reason_ = "a hop it cannot so much as take";
            } else {
                replan_reason_ = "a hop with no run-up behind it";
            }
            needs_replan_ = true;
        }
        return;
    }
    // Still walking up to it, or already too slow to take it: nothing to press yet.
    blocked_ticks_ = 0;
}

// How far the body still is from the near FACE of the cell it is walking into, measured on the axis
// it is being pressed on -- the step's own face.
double Goblin::face_distance(const Vector3& dir, const Vector3& cell, const Vector3& feet) const {
    if (std::fabs(dir.x) >= std::fabs(dir.z)) {
        return std::fabs(static_cast<double>(cell.x) + (dir.x > 0.0f ? 0.0 : 1.0) -
                         static_cast<double>(feet.x));
    }
    return std::fabs(static_cast<double>(cell.z) + (dir.z > 0.0f ? 0.0 : 1.0) -
                     static_cast<double>(feet.z));
}

double Goblin::lip_distance(const Vector3& dir, const Vector3& feet) const {
    if (std::fabs(dir.x) >= std::fabs(dir.z)) {
        return std::fabs(static_cast<double>(std::floor(feet.x)) + (dir.x > 0.0f ? 1.0 : 0.0) -
                         static_cast<double>(feet.x));
    }
    return std::fabs(static_cast<double>(std::floor(feet.z)) + (dir.z > 0.0f ? 1.0 : 0.0) -
                     static_cast<double>(feet.z));
}

// The head follows the walk: a couple of blocks along the direction of travel, and WALK_LOOK_PITCH
// below the horizontal, so the body's turn and the head's agree while it is going somewhere and the
// walk wears the downward look.
void Goblin::_pick_walk_look(const Vector3& dir) {
    Vector3 flat_dir(dir.x, 0.0f, dir.z);
    if (flat_dir.length_squared() <= 0.0f) return;
    flat_dir = flat_dir.normalized().rotated(Vector3(0, 1, 0),
                                             static_cast<real_t>(std::sin(sway_) * kWalkSwayYaw));
    flat_dir *= static_cast<real_t>(kWalkLookDistance);
    const Vector3 neck =
        tick_feet() + Vector3(0.0f, static_cast<real_t>(kWalkLookHeight), 0.0f);
    _set_look(neck + flat_dir -
              Vector3(0.0f, static_cast<real_t>(flat_dir.length() * std::tan(kWalkLookPitch)), 0.0f));
}

// Walk a blocked DIAGONAL by PRESSING it: a free-dominant wish the sim can take in one tick.
//
// A diagonal corner is two cells either side, and the planner allows the move when only ONE of them
// stops the body. The CHORD from this cell's middle to the next one's passes through the solid side,
// so the body cannot walk it as a straight line, and it must not go flat along the wall either. Two
// things have to hold: the wish keeps BOTH components, and the FREE axis is the larger one -- the
// resolver takes the larger horizontal motion first, and pressed-axis-first clips the tick while the
// box is still inside the wall's cell.
bool Goblin::slide_around(const Vector3& dir, const Vector3& feet, const Vector3& cell) {
    if (std::fabs(dir.x) <= 0.05f || std::fabs(dir.z) <= 0.05f) return false;
    const Vector3 halves[2] = {Vector3(dir.x, 0.0f, 0.0f), Vector3(0.0f, 0.0f, dir.z)};
    Vector3 walls[2];
    int32_t wall_count = 0;
    for (const Vector3& half : halves) {
        const Vector3 step = half.normalized();
        if (blocked(step, feet, kStepProbe)) walls[wall_count++] = step;
    }
    for (const Vector3& half : halves) {
        const Vector3 step = half.normalized();
        if (blocked(step, feet, kStepProbe)) continue;
        const bool rise =
            wall_count == 1 && steps_up(cell, feet) && has_floor_under(cell);
        if (!stands_after(step, feet, kStepProbe) && !rise &&
            !(wall_count == 1 && has_floor(cell, feet))) {
            continue;
        }
        wish_ = step;
        if (wall_count == 1) {
            wish_ = (step + walls[0] * static_cast<real_t>(kCornerPress)).normalized();
        }
        yaw_target_ = goblin::yaw_of(wish_);
        blocked_ticks_ = 0;
        // A corner that also RISES is a JUMP as well as a press. The climb branch in `_walk` cannot
        // take it: its probe is the chord, and the chord at one block up still runs into the wall
        // beside the step. Level corners never jump.
        if (rise) {
            if (face_distance(dir, cell, feet) <= kCornerJumpLead) {
                if (_rise_clock(feet, cell)) return true;
                jump_ = true;
                jumps_ += 1;
                leap_target_ = cell;
                trace_say(String("LEAP face=") +
                          String::num(face_distance(dir, cell, feet), 2) + " speed=" +
                          String::num(Vector2(sim_.get_velocity().x, sim_.get_velocity().z).length(),
                                      3) +
                          " target=" + UtilityFunctions::str(cell) + " wish=(" +
                          String::num(static_cast<double>(wish_.x), 2) + ", " +
                          String::num(static_cast<double>(wish_.z), 2) + ")");
            }
        }
        return true;
    }
    return false;
}
