#include "godot_bindings/goblin.hpp"

#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

#include "godot_bindings/goblin_config.hpp"
#include "godot_bindings/goblin_internal.hpp"

using namespace godot;
using namespace goblin_cfg;

// The sleep path, body by body.
//
// The policy itself is `src/engine/sleep_policy.cpp`, run for the whole crowd by
// `scripts/mob_crowd.gd` over `MobSleep`, and a parked body has its physics turned off -- so on the
// native path `_frame_body` never runs for one. What is here is the script's own copy of that
// policy, kept for the arms that compare the two (`MobCrowd.native_sleep` off), plus the two
// callbacks the native pass dispatches a park and a wake through. The numbers and their order are
// the script's; see docs/mob-plan.md item 30 for the measurements behind them.

bool Goblin::native_sleep() const {
    Node* c = crowd();
    if (c == nullptr) return false;
    return static_cast<bool>(c->get("native_sleep"));
}

bool Goblin::sleep_frame(double delta) {
    sleep_check_ = kSleepCheckEvery;
    const double distance = sleep_distance();
    // The cutoff once, not twice: it is a crowd property read and this frame is the hot path a
    // hundred bodies take every frame.
    const double line = sleep_awake_distance();
    // How far outside its line this body is, which is what decides whether it may skip frames at
    // all: near the line it is checked every frame, so a wake is one frame late and not one period.
    sleep_far_ = distance - line > kSleepNearMargin;
    if (!sleep_parked(distance, line)) {
        set_asleep(false);
        sleep_seconds_ = 0.0;
        sleep_window_ = 0.0;
        sleep_slept_ = false;
        return false;
    }
    sleep_seconds_ += delta;
    if (sleep_window_ > 0.0) {
        sleep_window_ -= delta;
        return false;
    }
    // Tier two: there is no glimpse to wait for at this range, so it parks on every frame it has
    // nothing to do.
    if (distance > kSleepFreezeRadius) return sleep_hold(delta);
    if (!sleep_slept_ && sleep_seconds_ < kSleepIdleBeforePark) return sleep_hold(delta);
    if (sleep_seconds_ < kSleepWakeEvery || !sleep_wake_slot()) return sleep_hold(delta);
    sleep_seconds_ = 0.0;
    sleep_window_ = kSleepWakeFor;
    set_asleep(false);
    return false;
}

bool Goblin::sleep_hold(double delta) {
    if (!asleep_ && sim_.valid() && sim_.get_velocity().length() > kSleepStillSpeed) {
        // Checked on the way IN only: once parked the crowd stops pushing it, so its velocity cannot
        // grow any further, and the check would be a bound call every frame for nothing.
        return false;
    }
    sleep_slept_ = true;
    const bool parking = !asleep_;
    drain_parked_damage();
    set_asleep(true);
    drawn_prev_ = drawn_cur_;
    if (sleep_support_pass(delta)) {
        // The ground went out from under it: WAKE it, do not just open the window. The window alone
        // left `asleep_` set, so the body stepped -- fell -- while still flagged parked.
        sleep_window_ = kSleepWakeFor;
        set_asleep(false);
        return true;
    }
    // Last, and only once the body is parked for certain: nothing integrates a parked body, so a
    // velocity it parks with is one it can never spend. `push` ADDS, so the negative is the exact
    // inverse and a body woken later starts at rest. Cleared HERE, not in `set_asleep`: the clearing
    // has to come after the frame's shove has had its chance.
    if (parking && asleep_ && enemy() == nullptr && sim_.valid()) {
        const Vector3 resting = sim_.get_velocity();
        if (resting != Vector3(0, 0, 0)) sim_.push(-resting);
    }
    return true;
}

double Goblin::sleep_distance() {
    Node3D* who = polled_player();
    if (who == nullptr) return static_cast<double>(goblin_cfg::kInf);
    return get_global_position().distance_to(who->get_global_position());
}

bool Goblin::sleep_parked(double distance, double line) {
    if (!route_.empty() || job_ != 0 || enemy() != nullptr) return false;
    // The hysteresis is on the way OUT only: a body parks past `line + SLEEP_HYSTERESIS` and, being
    // parked, wakes as soon as it is back inside `line`.
    if (!asleep_) line += kSleepHysteresis;
    if (distance <= line) return false;
    return sim_.valid() && sim_.is_on_ground();
}

double Goblin::sleep_awake_distance() {
    Node* c = crowd();
    if (c == nullptr) return kSleepRadius;
    const Variant cutoff = c->get("sleep_cutoff");
    if (cutoff.get_type() == Variant::FLOAT) {
        return std::min(kSleepRadius, static_cast<double>(cutoff));
    }
    return kSleepRadius;
}

bool Goblin::sleep_support_pass(double delta) {
    sleep_support_ -= delta;
    if (sleep_support_ > 0.0) return false;
    sleep_support_ = kSleepSupportEvery;
    if (!sim_.valid()) return false;
    const Vector3 feet = sim_.get_tick_position();
    return !sim_.is_solid_at(goblin::floori(feet.x), goblin::floori(feet.y) - 1,
                              goblin::floori(feet.z));
}

void Goblin::drain_parked_damage() {
    if (!sim_.valid()) return;
    const double hurt = sim_.consume_damage();
    if (hurt > 0.0) _take_hurt(hurt);
}

bool Goblin::sleep_wake_slot() {
    Node* c = crowd();
    if (c != nullptr && c->has_method("take_wake_slot")) {
        return static_cast<bool>(c->call("take_wake_slot"));
    }
    return true;
}

Dictionary Goblin::sleep_knobs() const {
    Dictionary knobs;
    knobs["radius"] = kSleepRadius;
    knobs["hysteresis"] = kSleepHysteresis;
    knobs["still_speed"] = kSleepStillSpeed;
    knobs["freeze_radius"] = kSleepFreezeRadius;
    knobs["idle_before_park"] = kSleepIdleBeforePark;
    knobs["wake_every"] = kSleepWakeEvery;
    knobs["wake_for"] = kSleepWakeFor;
    knobs["support_every"] = kSleepSupportEvery;
    knobs["check_every"] = kSleepCheckEvery;
    knobs["near_margin"] = kSleepNearMargin;
    knobs["wake_slots"] = 8;
    knobs["cutoff_budget"] = 0;
    return knobs;
}

// The three wake events, PUSHED when the value changes and not every frame: a route, a plan in
// flight, an enemy. A parked body is not stepped, so nothing here could otherwise notice that an
// alert gave it an enemy while it slept.
void Goblin::push_busy(bool force) {
    Node* c = crowd();
    if (!sim_.valid() || c == nullptr || !c->has_method("set_sleep_busy")) return;
    const bool busy = !route_.empty() || job_ != 0 || enemy() != nullptr;
    if (!force && busy == busy_pushed_) return;
    busy_pushed_ = busy;
    c->call("set_sleep_busy", sim_.ref(), busy);
}

void Goblin::_on_native_park() {
    if (!sim_.valid()) return;
    set_asleep(true);
    drawn_prev_ = drawn_cur_;
    set_physics_process(false);
}

void Goblin::_on_native_wake() {
    set_physics_process(true);
    set_asleep(false);
    push_busy(true);
}

void Goblin::set_asleep(bool on) {
    if (on == asleep_) return;
    asleep_ = on;
    if (!on) {
        // A parked body may have stopped taking render frames (`_process`): waking is where it
        // starts again, before anything else in this call can need a drawn frame.
        render_frames(true);
    }
    if (on) {
        // A stare does not survive going to sleep: a look it was holding when it parked would be
        // held for the whole sleep, and the target is the world as it was when the body parked.
        _clear_look();
        look_ticks_ = 0;
        gazing_ = false;
        // Staggered: a parked crowd must not all probe the ground on the same frame.
        sleep_support_ = UtilityFunctions::randf() * kSleepSupportEvery;
    }
    Node* c = crowd();
    if (c != nullptr && c->has_method("note_asleep")) c->call("note_asleep", on, sim_.ref());
}
