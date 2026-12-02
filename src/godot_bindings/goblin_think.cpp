#include "godot_bindings/goblin.hpp"

#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

#include "godot_bindings/goblin_config.hpp"
#include "godot_bindings/goblin_internal.hpp"
#include "godot_bindings/mob_crowd.hpp"

using namespace godot;
using namespace goblin_cfg;

// The 20 Hz decision layer and the fight.
//
// Everything here is in the sim's own ticks, so it reads the same at any frame rate: the idle clock,
// the glance, the stuck clock and the chase's patience. The order inside `_advance_ticks` is the
// script's, because a goblin being hit is not looking at a pebble -- the fight is answered first, an
// inspection owns the head for its three seconds, and only a body with nothing else to do rolls for
// a glance or a stroll.
//
// What a body FIGHTS FOR is not here: `decide_behavior` answers that from the profile the body
// carries, so a passive body, a fed wolf and a guard at its post are three profiles rather than
// three branches in this file. What is here is the machinery -- the planner, the route, the swim,
// the swing and the patience -- which every mob shares.

void Goblin::_advance_ticks(int32_t ticks) {
    // Bound for probes, like `_walk`: a body without a sim has no clock to advance from.
    if (!sim_.valid()) return;
    // A plan that never came back is a body that never asks again, because every re-ask waits on
    // `job_ == 0`. Checked before the fight, so a chase whose answer was lost asks again on this same
    // tick rather than on the next one.
    expire_plan(static_cast<int32_t>(sim_.get_tick_count()));
    sway_ = std::fmod(sway_ + goblin::kTau * static_cast<double>(ticks) / kWalkSwayTicks,
                      goblin::kTau);
    // A glance is held whether it is walking or not, so its clock runs before either roll: what is
    // left of it is what decides whether the watch may take the head.
    look_ticks_ = std::max(look_ticks_ - ticks, 0);
    // The FIGHT first, always: a goblin being hit is not looking at a pebble. A loot errand cannot
    // survive one either -- `_cancel_loot` drops whatever it had in hand undecided.
    _update_enemy(ticks);
    if (enemy() != nullptr) _cancel_loot();
    // An inspection OWNS the head and the body for its three seconds, and this returns before the
    // gaze and before the route block below. Both have to be skipped: `_update_gaze` would take the
    // head for a player inside LOOK_AT_RANGE, and the idle block would `_clear_look()` when its
    // glance ran out -- which would cancel the inspection's own look once a second.
    if (inspect_ticks_ > 0) {
        inspect_tick(ticks);
        return;
    }
    _update_gaze(ticks);
    // The crowd's mutual push, once per tick for every registered body: the first goblin to tick
    // solves the whole set and the rest are no-ops.
    int64_t push_mark = 0;
    MobCrowd* c = crowd_node();
    if (profiling_) push_mark = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec());
    if (c != nullptr) c->push_tick(static_cast<int32_t>(sim_.get_tick_count()));
    if (profiling_) push_us_ = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec()) - push_mark;
    // Whether this body may stroll, loot and shout is the POLICY's answer, not a
    // second read of the profile here: `idle` is the function `decide` starts from,
    // so a rule changed there is a rule changed for the body too. Read past the
    // inspection's early return: a body whose head is taken never reaches it, and
    // three profile reads a tick it cannot use is three too many.
    const VoxelEngine::BehaviorAmbient ambient = VoxelEngine::BehaviorPolicy::idle(behavior_);
    // A loot errand: walking to the pile it noticed, or looking around for one. Neither returns --
    // the route block below still has to level-check, count stuck ticks and re-plan. The errand is
    // the profile's: a body whose activity has no looter does not scan for piles at all.
    if (!goblin::is_inf(loot_target_)) {
        loot_travel();
    } else if (ambient.loot) {
        _loot_look(ticks);
    }
    if (route_.empty()) {
        if (idle_ticks_ > 0) idle_ticks_ = std::max(idle_ticks_ - ticks, 0);
        // Both rolls are per TICK, so they are stated per tick and scaled by the ticks this call
        // covers -- a frame rate can never make a goblin wander more.
        // The body follows the head on the player's own rule: what it wants to face is dragged
        // round to keep the look inside that much of the body, and `turn` eases it there.
        if (looking_) {
            const double diff = goblin::wrapf(look_yaw() - yaw_, -goblin::kPi, goblin::kPi);
            if (std::fabs(diff) > kBodyMaxYaw) {
                yaw_target_ = goblin::wrapf(
                    look_yaw() - (diff > 0.0 ? kBodyMaxYaw : -kBodyMaxYaw), -goblin::kPi,
                    goblin::kPi);
            }
        }
        // The glance and the watch take turns at the head rather than one outranking the other.
        if (enemy() == nullptr && look_ticks_ == 0 && !gazing_ &&
            goblin::is_inf(loot_target_)) {
            // A glance is a glance: its hold running out is the head going back to straight ahead,
            // and only then does the roll get another chance at one.
            _clear_look();
            if (UtilityFunctions::randf() < kLookChance * ticks) {
                look_ticks_ = static_cast<int32_t>(
                    UtilityFunctions::randi_range(kLookHoldMin, kLookHoldMax));
                pick_look();
            }
        }
        // ...and a body whose activity has no ambient half does not stroll: it stands where it is
        // until something gives it a reason to move, which is what makes a pursuer a pursuer.
        if (enemy() == nullptr && idle_ticks_ == 0 && job_ == 0 &&
            goblin::is_inf(loot_target_) && sim_.is_on_ground() && ambient.wander &&
            UtilityFunctions::randf() < kStrollChance * ticks) {
            stroll();
        }
    } else {
        const Vector3 feet = tick_feet();
        // Only while STANDING: a body in the air is not at its route's level by definition, and a
        // plan made while falling anchors its start on the ground the fall is headed for.
        if (sim_.is_on_ground() &&
            !_route_level_ok(route_[static_cast<size_t>(next_)], feet)) {
            // A plan whose next cell is not at this body's level cannot be walked, and asking again
            // from the same cell gets the same answer. A STROLL drops the goal there and stands until
            // the roll picks another one; a chase re-asks, because its goal is the player.
            replan_reason_ = "the ground moved (level slip)";
            if (enemy() == nullptr) {
                trace_route_dropped();
                goal_ = Vector3(0, 0, 0);
                planned_goal_ = Vector3(0, 0, 0);
                planned_from_ = goblin::inf();
                needs_replan_ = false;
                _abandon_route();
                return;
            }
            needs_replan_ = true;
        }
        const double gap = flat(route_[static_cast<size_t>(next_)], feet).length();
        if (gap < closest_ - 0.02) {
            closest_ = gap;
            stuck_ticks_ = 0;
        } else {
            stuck_ticks_ += ticks;
            if (stuck_ticks_ > kStuckTicks) {
                replan_reason_ = "not getting closer (stuck)";
                needs_replan_ = true;
                stuck_ticks_ = 0;
            }
        }
        if (needs_replan_ && job_ == 0 && goal_ != Vector3(0, 0, 0)) {
            // ...and not on the next frame. A plan this body has just refused comes back identical
            // from the same place, so an immediate re-ask is a loop at the frame rate rather than an
            // answer. A chase waits its own re-plan clock before asking again.
            if (enemy() != nullptr && repath_ticks_ > 0) return;
            needs_replan_ = false;
            repath_ticks_ = static_cast<int32_t>(
                UtilityFunctions::randi_range(kChaseRepathMin, kChaseRepathMax));
            closest_ = kInf;
            blocked_ticks_ = 0;
            // A chase re-asks with the CHASE's budget, which is the one that escalates. Anything
            // else re-asks with the budget its goal was planned with.
            if (enemy() != nullptr) {
                walk_to(goal_, chase_expansion_cap(), chase_ms_);
            } else {
                walk_to(goal_, goal_expansions_, goal_max_ms_);
            }
        }
    }
}

// The fight, when there is one: chase and swing, or run once it is badly hurt. Everything about
// it is the machinery this body already has -- the planner walks the chase, the look drags the body
// round, and the pace is the speed table. What it fights FOR, and whether it fights at all, is the
// profile's: `decide_behavior` is a pure function of the profile and this body's state, so a
// passive body, a fed wolf and a guard at its post answer here without a branch on the mob.
void Goblin::_update_enemy(int32_t ticks) {
    if (!sim_.valid()) return;
    Node3D* target = enemy();
    // A HUNTING body gives itself a reason before the fast path below would return it to idle: the
    // player it can see, inside its aggro range. The sight ray costs, so a body with no target asks
    // every `kHuntScanTicks` (half a second), not every tick.
    if (target == nullptr) {
        if (hunt_scan_ticks_ > 0) {
            hunt_scan_ticks_ -= ticks;
        } else {
            hunt_scan_ticks_ = kHuntScanTicks;
            if (hunt_player()) target = enemy();
        }
    }
    // The goblin's own fast path, and a body that has nothing to be territorial about: without a
    // target and without a place, there is no decision to make.
    if (target == nullptr && behavior_.territory == VoxelEngine::Territory::None && !provoked_) {
        fleeing_ = false;
        return;
    }
    // The anger runs out while it is being spent, and it is the window that ends a fight nobody
    // won: it decays here, before the policy reads it, so a window that ran out on this tick is
    // the tick the fight ends.
    if (target != nullptr) anger_ticks_ = std::max(anger_ticks_ - ticks, 0);
    const VoxelEngine::BehaviorDecision decision = decide_behavior(target);
    // A target that died, an anger window that ran out, a distance past the leash, and a
    // disposition that just turned off (a fed wolf, a passive body) all answer the same thing, and
    // that one thing is what ends the fight: the target goes and the route to it goes with it.
    // Going home comes first, because it is the one decision that DROPS the
    // target on arrival rather than now: a body that gave up on the tick it
    // stepped out of its radius would stand outside its place instead of
    // walking back to it, which is what a guard post is.
    if (decision.home) {
        _walk_home(ticks);
        return;
    }
    if (decision.give_up) {
        _give_up();
        return;
    }
    // A body that was hit and took no target still runs: from the place the hit
    // came from, which is the direction its own memory holds. The goblin always
    // takes the puncher inside its aggro range, so this is the passive rule.
    const Vector3 feet = tick_feet();
    const Vector3 enemy_at =
        target != nullptr ? target->get_global_position() : threat_at_;
    const double gap = target != nullptr ? feet.distance_to(enemy_at) : 0.0;
    if (decision.flee) {
        // The transition into the run-away: entering it drops what the chase planned, and the
        // sprint itself is re-picked on the chase's own clock.
        if (!fleeing_) {
            fleeing_ = true;
            closing_ = false;
            repath_ticks_ = 0;
            _abandon_route();
        }
        speed_state_ = "fleeing";
        run_away(feet, enemy_at, ticks);
        // ...and it RUNS whatever the planner said. `run_away` only asks; the answer may be nowhere
        // to go, and this branch used to return with `wish_` at zero, so the body stood still while
        // the player beat it to death. `closing_` is the direct steer, which for a body that is
        // running points away from what it is running from.
        closing_ = route_.empty();
        return;
    }
    if (target == nullptr) return;
    // A body that is no longer below its threshold is no longer running: a healed mob that kept
    // running for the rest of its life was the one thing the old branch could not end, because
    // nothing set the flag back.
    fleeing_ = false;
    speed_state_ = "chasing";
    // It watches what it is fighting: the head on the player's eyes, and the body dragged round after
    // it by the same rule every other look uses.
    _set_look(enemy_at + Vector3(0.0f, static_cast<real_t>(kPlayerEyeHeight), 0.0f));
    attack_ticks_ = std::max(attack_ticks_ - ticks, 0);
    // The reach has a slack on the way out: inside it, it stops and swings; it only takes the walk up
    // again once the player is past the reach by the profile's slack, so a boundary it hovers on does
    // not have it dropping and re-planning a route every tick. ...and it has to be able to SEE what it
    // is hitting: a reach without a look is a goblin swinging through a wall.
    in_reach_ = decision.in_reach;
    if (in_reach_) {
        // The reach is where it swings, not where it stops walking: inside it the route is dropped
        // and it closes the last pace straight at the player.
        closing_ = decision.press;
        if (!route_.empty()) stop_walking();
        if (attack_ticks_ == 0) {
            attack_ticks_ = kAttackTicks;
            swing(feet);
        }
        return;
    }
    // A target standing IN liquid is still the case a route cannot answer: the goal's ring anchors on
    // DRY ground, so a chase after a player in a pond resolves to the bank. In liquid, or with the
    // target in liquid, it wades and swims straight at them instead.
    wet_target_ = sim_.is_liquid_at(goblin::floori(enemy_at.x),
                                    goblin::floori(enemy_at.y + 0.1f),
                                    goblin::floori(enemy_at.z));
    if (wet_target_ || sim_.is_in_water()) {
        closing_ = decision.press;
        // A body in the water KEEPS its route: the swim walks it. On DRY land it is still dropped:
        // there `closing_` walks straight at the target, and a route held while it does is a route
        // nothing reads.
        if (!sim_.is_in_water() && !route_.empty()) stop_walking();
        return;
    }
    closing_ = false;
    // A crowd field hands out SHORT segments: running out of one is the next segment being due, not
    // the chase ending, so it is asked for here -- before the patience clock below counts an empty
    // route -- and only a segment that cannot be had falls through to the patience.
    if (route_.empty() && flowing_) {
        if (flow_route(enemy_at)) return;
        flowing_ = false;
    }
    // Nothing to walk, with the player out of reach: the plans are coming back with nowhere to go,
    // and without this it stood at that frontier until its anger ran out.
    if (route_.empty()) {
        // ...but a body paddling out of a pond has nowhere to walk for a reason the chase cannot fix.
        // A plan that answers with the CELL IT IS STANDING IN is the planner saying there is no move
        // to make, and standing under the patience for it reads as a frozen goblin. In sight and
        // close, the last pace is walked at it instead -- and only for a target the press can reach:
        // the press never jumps, so a target even two blocks up is a wall this branch would press at.
        if (decision.press) {
            closing_ = true;
            chase_wait_ticks_ = 0;
            step_at(feet, enemy_at);
            return;
        }
        if (!sim_.is_in_water()) {
            // The first tick of the wait, not every one of them: a spell with nothing to walk is the
            // one state that looks like a frozen goblin.
            if (chase_wait_ticks_ == 0) {
                trace_say(String("chase has nowhere to walk: job=") + String::num_int64(job_) +
                          " sees=" + UtilityFunctions::str(sees(feet, enemy_at)) + " gap=" +
                          String::num(gap, 2) + " route=0");
            }
            chase_wait_ticks_ += ticks;
        }
        if (chase_wait_ticks_ > kChaseWaitTicks) {
            trace_say(String("chase patience spent after ") + String::num_int64(chase_wait_ticks_) +
                      " ticks (job=" + String::num_int64(job_) + ", gap=" + String::num(gap, 2) +
                      ")");
            _give_up();
            return;
        }
    } else {
        chase_wait_ticks_ = 0;
    }
    repath_ticks_ -= ticks;
    if (repath_ticks_ > 0) return;
    // Asked again only when the answer could differ: there is no route, or the player has moved a
    // block since the last ask. Re-planning on a timer instead flips between two near-equal answers
    // -- a three-block drop against a few blocks of walking round -- and that reads as a mob
    // changing its mind.
    if (job_ == 0 && (route_.empty() || planned_goal_.distance_to(enemy_at) >= 1.0f)) {
        repath_ticks_ = static_cast<int32_t>(
            UtilityFunctions::randi_range(kChaseRepathMin, kChaseRepathMax));
        // One field answers the whole pack: when enough goblins are chasing the same target the
        // crowd's shared field is asked for first, and this body's own plan is the fallback.
        if (flow_route(enemy_at)) return;
        // A chase is planned with the chase's own budget: the stroll's cut the search off and the
        // goblin walked to the nearest place it could reach instead of the far one it needed.
        walk_to(enemy_at, chase_expansion_cap(), chase_ms_);
    }
}

// One blow. Through the player's own hit entry when the build has one -- that is the version that
// brings the hurt window, the lean and the push away from the goblin with it -- and by the health it
// costs otherwise.
void Goblin::swing(const Vector3& feet) {
    Node3D* target = enemy();
    if (target == nullptr) return;
    if (target->has_method("take_mob_hit")) {
        target->call("take_mob_hit", damage_, feet);
    } else if (target->has_method("get_health") && target->has_method("set_health")) {
        const double left = static_cast<double>(target->call("get_health")) - damage_;
        target->call("set_health", static_cast<int32_t>(std::round(left)));
    }
}

// A sprint of the run-away: away from the player, with a little scatter, a few blocks at a time.
// Re-planned on the same interval as the chase, so a player following it is answered rather than run
// from in one stale direction.
void Goblin::run_away(const Vector3& feet, const Vector3& enemy_at, int32_t ticks) {
    repath_ticks_ -= ticks;
    if (repath_ticks_ > 0) return;
    // Same rule as the chase: a sprint of the run-away is kept until it has been run or the player
    // has moved a block, rather than re-picked every few ticks into a new direction.
    if (job_ != 0 || (!route_.empty() && planned_goal_.distance_to(enemy_at) < 1.0f)) return;
    repath_ticks_ = static_cast<int32_t>(
        UtilityFunctions::randi_range(kChaseRepathMin, kChaseRepathMax));
    Vector3 away = feet - enemy_at;
    away.y = 0.0f;
    if (away.length_squared() < 0.01f) {
        away = Vector3(static_cast<real_t>(UtilityFunctions::randf_range(-1.0, 1.0)), 0.0f,
                       static_cast<real_t>(UtilityFunctions::randf_range(-1.0, 1.0)));
    }
    away = away.normalized().rotated(
        Vector3(0, 1, 0), static_cast<real_t>(UtilityFunctions::randf_range(-0.45, 0.45)));
    // Aimed at the GROUND of the column eight blocks off, not at a height over it. A fixed height
    // above the feet is only a hint, and a hint that lands inside rising ground is a cell in the
    // hill: the planner anchors a goal on the level it is given.
    Vector3 aim = feet + away * static_cast<real_t>(behavior_.flee_radius) +
                  Vector3(0, static_cast<real_t>(kStrollUp), 0);
    const Vector3 stand = _stand_over(goblin::floori(aim.x), goblin::floori(aim.z), feet.y);
    if (stand != Vector3(0, 0, 0)) aim = stand;
    walk_to(aim, kChaseExpansions, kChaseMaxMs);
}

// Off the fight: back to wandering, at the wandering pace.
void Goblin::_give_up() {
    trace_say(String("chase ends (anger=") + String::num_int64(anger_ticks_) + " wait=" +
              String::num_int64(chase_wait_ticks_) + "/" + String::num_int64(kChaseWaitTicks) +
              " route=" + String::num_int64(static_cast<int64_t>(route_.size())) + " job=" +
              String::num_int64(job_) + ")");
    chase_ms_ = kChaseMaxMs;
    enemy_id_ = 0;
    fleeing_ = false;
    closing_ = false;
    wet_target_ = false;
    chase_wait_ticks_ = 0;
    anger_ticks_ = 0;
    in_reach_ = false;
    attack_ticks_ = 0;
    repath_ticks_ = 0;
    needs_replan_ = false;
    blocked_ticks_ = 0;
    goal_ = Vector3(0, 0, 0);
    planned_goal_ = Vector3(0, 0, 0);
    planned_from_ = goblin::inf();
    // ...and the hit it remembers goes with the target: a body that is no longer
    // fighting is not running from a blow it took in a fight that is over, and a
    // stale direction is a body that runs away from nothing.
    provoked_ = false;
    threat_at_ = Vector3(0, 0, 0);
    speed_state_ = "idle";
    _abandon_route();
}

// A point to look at, within LOOK_RANGE of its own feet and around its own height. The game picks a
// random spot around a standing mob the same way, and it is the HEAD that turns to it: the body never
// turns on the spot, it only faces where it walks.
void Goblin::pick_look() {
    const double angle = UtilityFunctions::randf() * goblin::kTau;
    const double distance = UtilityFunctions::randf_range(1.5, kLookRange);
    // Mostly at the ground in front of it, sometimes level, rarely up: that spread is what gives the
    // 20-odd-degree downward glance when the roll lands on a near spot.
    _set_look(tick_feet() +
              Vector3(static_cast<real_t>(std::cos(angle) * distance),
                      static_cast<real_t>(UtilityFunctions::randf_range(kLookDownLo, kLookUpHi)),
                      static_cast<real_t>(std::sin(angle) * distance)));
}

// A player in reach, watched the way the game's own look-at-player goal does it: the roll starts it,
// the hold runs it out, and either walking out of range or the hold ending stops it. Nothing about it
// is a check for sight -- the goal's own test is distance.
void Goblin::_update_gaze(int32_t ticks) {
    Node3D* who = polled_player();
    if (who == nullptr) {
        gazing_ = false;
        return;
    }
    const Vector3 eyes = polled_eyes(who);
    const Vector3 feet = tick_feet();
    if (gazing_) {
        gaze_ticks_ -= ticks;
        if (gaze_ticks_ > 0 && eyes.distance_to(feet) <= kLookAtRange) {
            _set_look(eyes);
            return;
        }
        gazing_ = false;
        return;
    }
    // The head has to be free: a glance being held is the other goal winning this one's flag, and
    // the game's watch goal cannot start until it lets go.
    if (look_ticks_ <= 0 && eyes.distance_to(feet) <= kLookAtRange &&
        UtilityFunctions::randf() < kLookAtChance * ticks) {
        gazing_ = true;
        gaze_ticks_ = static_cast<int32_t>(UtilityFunctions::randi_range(kLookAtMinTicks,
                                                                        kLookAtMaxTicks));
        _set_look(eyes);
    }
}
