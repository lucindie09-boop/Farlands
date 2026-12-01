#include "godot_bindings/goblin.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

#include "godot_bindings/goblin_config.hpp"
#include "godot_bindings/goblin_internal.hpp"

using namespace godot;
using namespace goblin_cfg;

// The body's two frames, in the script's own order and split.
//
// `_physics_process` is the F3 screen's row and wraps the whole frame; `_frame_body` is the crowd
// poll and the sleep test; `_body_step` is the 20 Hz decision layer, the steering and the sim step;
// `_process` is the drawn frame -- the interpolated position and the facing's ease, which are not
// the clock the body moves on. The split exists because the F3 screen's four goblin columns have to
// add up to the crowd's own total, so every phase is measured where the script measured it.

void Goblin::_physics_process(double delta) {
    if (!sim_.valid()) return;
    // `-1` is "not being timed", so the clock reads are not paid for at all while nobody is
    // looking.
    int64_t stamp = -1;
    Node* c = crowd();
    profiling_ = false;
    if (c != nullptr) profiling_ = static_cast<bool>(c->get("profiling"));
    if (profiling_) stamp = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec());
    _frame_body(delta);
    if (stamp >= 0 && c != nullptr) {
        c->call("note_profile", static_cast<int64_t>(Time::get_singleton()->get_ticks_usec()) - stamp,
                tick_us_, push_us_, steer_us_, step_us_, poll_us_, hold_us_, drain_us_);
    }
}

void Goblin::_frame_body(double delta) {
    tick_us_ = 0;
    push_us_ = 0;
    steer_us_ = 0;
    step_us_ = 0;
    poll_us_ = 0;
    hold_us_ = 0;
    drain_us_ = 0;
    int64_t start = 0;
    if (profiling_) start = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec());
    // The crowd's own policy runs the whole crowd before any body, from its `_physics_process` at
    // priority -1000, and a park turns THIS body's physics off -- so a parked body never reaches
    // this function at all and there is nothing to throttle, poll or test here.
    if (native_sleep()) {
        _body_step(delta, start);
        return;
    }
    // A parked body's frame is budgeted: the damage drain -- the one thing that has to run every
    // frame, or a hit waits for the check -- runs, and the rest waits for `SLEEP_CHECK_EVERY`. An
    // enemy anywhere skips the throttle: a body that has been hit is a body that is awake.
    if (asleep_ && sleep_check_ > 0.0 && enemy() == nullptr && sleep_far_) {
        sleep_check_ -= delta;
        sleep_hold(delta);
        if (profiling_) {
            hold_us_ = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec()) - start;
        }
        return;
    }
    // The crowd resolves the player, its eye point and the dropped-items node ONCE for every body
    // this frame, and re-ranks its sleep budget; this body only asks it to. Parked bodies ask too,
    // and must: the ranking is what tells them the player has come close enough.
    Node* c = crowd();
    if (c != nullptr && c->has_method("poll_tick")) c->call("poll_tick");
    const bool slept = sleep_frame(delta);
    if (profiling_) {
        poll_us_ = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec()) - start;
        start = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec());
    }
    if (slept) return;
    _body_step(delta, start);
}

void Goblin::_body_step(double delta, int64_t start) {
    // Timers move in the sim's own 20 Hz ticks, not in frames: a frame is whatever the machine
    // renders at, and 50 ticks of "stuck" has to mean the same second wherever.
    const int32_t now = static_cast<int32_t>(sim_.get_tick_count());
    const int32_t ticks = now - static_cast<int32_t>(last_ticks_);
    last_ticks_ = now;
    // The DECISION layer runs once per TICK, not once per physics frame. `_steer` is a handful of
    // collision probes, the route bookkeeping and the hops, and the sim only consumes its answer on
    // a tick; `wish_` and `jump_` persist between ticks, and `MobBody::step` queues a jump to the
    // sim's next tick.
    int64_t mark = 0;
    if (profiling_) {
        drain_us_ = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec()) - start;
        mark = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec());
    }
    if (ticks > 0) {
        _advance_ticks(ticks);
        if (profiling_) {
            tick_us_ = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec()) - mark;
            mark = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec());
        }
        _steer();
        // The decisions may have taken or dropped a route, a plan or an enemy: the policy is told
        // only when that changed.
        push_busy();
        if (profiling_) {
            steer_us_ = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec()) - mark;
            mark = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec());
        }
    }
    sim_.step(delta, wish_, jump_, false, false, static_cast<float>(yaw_),
               static_cast<float>(get_speed_multiplier()));
    jump_ = false;
    // The sim's own interpolated position, sampled once per physics frame; `_process` draws the
    // rendered frame between this one and the last.
    drawn_prev_ = drawn_cur_;
    drawn_cur_ = sim_.get_position();
    set_global_position(drawn_cur_);
    if (!render_on_ &&
        (drawn_cur_ != drawn_prev_ ||
         std::fabs(goblin::wrapf(yaw_ - yaw_target_, -goblin::kPi, goblin::kPi)) >= kTurnSettled)) {
        render_frames(true);
    }
    // The step's own share, with the sample that belongs to it.
    if (profiling_) {
        step_us_ = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec()) - mark;
        mark = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec());
    }
    // A fall past `SAFE_FALL_DISTANCE` enters the sim's queue as a Fall source like any other, and
    // breath and contact damage ride the same queue, which is why this is the drain rather than a
    // fall-only counter. The native policy drains EVERY body's damage before any body runs, so the
    // queue is already empty here; this drain is the old path's. Draining twice would silently eat
    // a hit that landed between the two.
    if (!native_sleep()) {
        const double hurt = sim_.consume_damage();
        if (hurt > 0.0) _take_hurt(hurt);
    }
    // The damage drain, in the same column as the tick-count read that opened it.
    if (profiling_) {
        drain_us_ += static_cast<int64_t>(Time::get_singleton()->get_ticks_usec()) - mark;
    }
}

// Drawing, which is not the clock the body moves on. Physics runs 60 times a second and a frame is
// drawn far more often than that, so a body placed only in `_physics_process` holds still for
// several frames and then jumps. Placing it between the last two physics samples is the engine's own
// rule for a hand-interpolated body.
void Goblin::_process(double delta) {
    if (!sim_.valid()) return;
    int64_t stamp = -1;
    if (profiling_) stamp = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec());
    const double fraction = Engine::get_singleton()->get_physics_interpolation_fraction();
    set_global_position(drawn_prev_.lerp(drawn_cur_, static_cast<real_t>(fraction)));
    // The facing turns on the drawn frame too, not once per physics step: a body that updates its
    // rotation at 60 Hz while its position interpolates at the display's rate reads as stepping
    // behind its own head. `turn` takes a delta and is frame-rate correct.
    turn(delta);
    Node* c = crowd();
    if (stamp >= 0 && c != nullptr) {
        c->call("note_process", static_cast<int64_t>(Time::get_singleton()->get_ticks_usec()) - stamp);
    }
    // A parked body has nothing to draw: its pose is held and its two interpolation ends are equal.
    // Once the turn it parked in has finished, it stops taking a render frame at all.
    if ((asleep_ || drawn_prev_ == drawn_cur_) &&
        std::fabs(goblin::wrapf(yaw_ - yaw_target_, -goblin::kPi, goblin::kPi)) < kTurnSettled) {
        render_frames(false);
    }
}

void Goblin::render_frames(bool on) {
    if (on == render_on_) return;
    render_on_ = on;
    set_process(on);
}

// Standing still it looks about, slowly. There is no head rig here, so the body's own picture
// turning is what "looking" is. The ease is per FRAME, not per tick: `TURN_EASE` is a share of the
// turn per tick, and a frame carries a share of a tick.
void Goblin::turn(double delta) {
    Node3D* m = model();
    if (!yaw_ready_) {
        if (m == nullptr) return;
        // Whatever the spawn tool turned it to face is where the turning starts.
        yaw_ = m->get_rotation().y;
        yaw_target_ = yaw_;
        yaw_ready_ = true;
    }
    if (m == nullptr) return;
    // `blend`, not `ease`: the built-in's name is not a variable's to take.
    const double blend = 1.0 - std::pow(1.0 - kTurnEase, delta * kTickRate);
    yaw_ = Math::lerp_angle(yaw_, yaw_target_, std::clamp(blend, 0.0, 1.0));
    Vector3 rotation = m->get_rotation();
    rotation.y = static_cast<real_t>(yaw_);
    m->set_rotation(rotation);
}

// Put the body somewhere else with no velocity (a probe, a future respawn): the same reset the
// player's own node does. `to`, not `position`: Node3D already has a property by that name.
void Goblin::teleport(const Vector3& to) {
    if (!sim_.valid()) return;
    sim_.reset(to);
    // Both drawn samples move with it, or the next frame interpolates from where it used to be and
    // the body slides across the gap.
    drawn_prev_ = to;
    drawn_cur_ = to;
    set_global_position(to);
    _abandon_route();
}
