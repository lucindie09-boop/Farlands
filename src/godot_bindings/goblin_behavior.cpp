#include "godot_bindings/goblin.hpp"

#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <string>

#include "godot_bindings/goblin_config.hpp"
#include "godot_bindings/goblin_internal.hpp"
#include "godot_bindings/player_controller.hpp"

using namespace godot;
using namespace goblin_cfg;

namespace {

// Whether a target is dead, asked natively for the two things a target IS in
// this game -- the player and another body -- so a fight costs no script
// dispatch per body per decision. The `has_method` fallback is for a scripted
// stand-in (a probe's stub target), which is the only node left that is neither.
bool target_is_dead(Node3D* target) {
    if (target == nullptr) return false;
    if (const auto* player = Object::cast_to<PlayerController>(target)) return player->is_dead();
    if (const auto* mob = Object::cast_to<Goblin>(target)) return mob->is_dead();
    return target->has_method("is_dead") && static_cast<bool>(target->call("is_dead"));
}

} // namespace

// The body's behaviour, as data: which profile it runs, the state a decision is
// made from, and the one place the policy is asked.
//
// Nothing here decides anything: the profile is read from the registry at spawn
// and the answer comes from `BehaviorPolicy::decide`, which is a pure function of
// the profile and this state. That is what keeps a second mob from being a
// second branch in the hot path -- a body's behaviour is the profile it carries.

void Goblin::apply_behavior() {
    // The defaults first, so a registry with no entry is a goblin rather than a
    // body with no behaviour: `BehaviorProfile`'s own fields ARE the goblin's
    // numbers (`goblin_config.hpp`), and `tests/test_mob_behavior.cpp` holds the
    // two in step.
    behavior_ = VoxelEngine::BehaviorProfile{};
    const std::string mob(mob_type_.utf8().get_data());
    behavior_.name = mob;
    const VoxelEngine::BehaviorProfile* found =
        VoxelEngine::BehaviorRegistry::get_instance().for_mob(mob);
    if (found != nullptr) behavior_ = *found;
}

void Goblin::set_prop_behavior(const String& name) {
    const std::string wanted(name.utf8().get_data());
    if (wanted.empty()) {
        apply_behavior();
        return;
    }
    behavior_ = VoxelEngine::BehaviorProfile{};
    behavior_.name = wanted;
    const VoxelEngine::BehaviorProfile* found =
        VoxelEngine::BehaviorRegistry::get_instance().find(wanted);
    if (found != nullptr) behavior_ = *found;
}

String Goblin::get_prop_behavior() const {
    return String(behavior_.name.c_str());
}

VoxelEngine::BehaviorState Goblin::behavior_state(Node3D* target) const {
    VoxelEngine::BehaviorState state;
    state.health = static_cast<float>(health_);
    state.max_health = static_cast<float>(max_health_);
    state.follow_range = static_cast<float>(follow_range_);
    state.was_in_reach = in_reach_;
    state.anger_ticks = anger_ticks_;
    state.has_home = has_home_;
    if (has_home_) {
        state.home_distance =
            static_cast<float>(goblin::flat_length(tick_feet(), home_));
    }
    state.has_target = target != nullptr;
    // ...and whether it was hit, which is what makes a passive body run from the
    // place the hit came from while it has no anger to spend.
    state.provoked = provoked_;
    if (target == nullptr) {
        // A run-away with no target measures from the HIT: without that distance
        // it never reaches its own `flee_distance` and runs for the rest of its
        // life, which is the one state a passive body can be stuck in.
        if (provoked_) state.away = static_cast<float>(goblin::flat_length(tick_feet(), threat_at_));
        return state;
    }
    const Vector3 feet = tick_feet();
    const Vector3 at = target->get_global_position();
    state.gap = static_cast<float>(feet.distance_to(at));
    // `sees` feeds only decisions inside the profile's own sight ranges -- the
    // reach, the close-press gap, the aggro ring -- so past the widest of them
    // the flag is never read and the block ray, one step per fraction of a
    // block of gap, is skipped. A crowd at a hundred blocks was paying it per
    // body per tick for an answer nothing could use.
    const float sight_range = std::max({behavior_.close_gap,
                                        behavior_.reach + behavior_.reach_slack,
                                        behavior_.aggro_range});
    state.sees = state.gap <= sight_range && sees(feet, at);
    state.away = static_cast<float>(goblin::flat_length(feet, at));
    state.dy = static_cast<float>(static_cast<double>(at.y) - static_cast<double>(feet.y));
    state.target_dead = target_is_dead(target);
    state.has_route = !route_.empty();
    // The two liquid cases a route cannot answer: this body in it, and the target
    // in it. Both are the world's answers, so the policy stays a pure function.
    if (sim_.valid()) {
        state.wet = sim_.is_in_water() ||
                    sim_.is_liquid_at(goblin::floori(at.x), goblin::floori(at.y + 0.1f),
                                       goblin::floori(at.z));
    }
    // What this body IS at the moment, as the bits a conditional hostility reads:
    // a fed goblin stopped being hostile is the same rule a tamed wolf is.
    if (fed_) state.suppressors = static_cast<uint8_t>(state.suppressors |
                                                      static_cast<uint8_t>(VoxelEngine::Suppressor::Fed));
    if (tamed_) {
        state.suppressors = static_cast<uint8_t>(state.suppressors |
                                                static_cast<uint8_t>(VoxelEngine::Suppressor::Tamed));
    }
    return state;
}

void Goblin::provoke(const Vector3& at) {
    provoked_ = true;
    threat_at_ = at;
}

VoxelEngine::BehaviorDecision Goblin::decide_behavior(Node3D* target) const {
    return VoxelEngine::BehaviorPolicy::decide(behavior_, behavior_state(target));
}

// A HUNTING profile gives itself a target: the player it can see, inside its aggro range, when it
// is not already fighting. This is the body's half of the rule -- the policy stays pure and is
// never told the world -- and the only place `hunts` is read; what the body then does about the
// target is `decide`'s answer. True only when a target was TAKEN, so the caller re-reads `enemy()`.
bool Goblin::hunt_player() {
    if (!behavior_.hunts || !sim_.valid()) return false;
    if (enemy() != nullptr) return false;
    Node3D* who = polled_player();
    if (who == nullptr || target_is_dead(who)) return false;
    const Vector3 feet = tick_feet();
    const Vector3 at = who->get_global_position();
    const double gap = feet.distance_to(at);
    if (gap > behavior_.aggro_range) return false;
    // The same block ray a fight's swing needs: a zombie does not see through a wall, and a body
    // that could would walk at the player from inside a hill.
    if (!sees(feet, at)) return false;
    enemy_id_ = who->get_instance_id();
    anger_ticks_ = static_cast<int32_t>(
        UtilityFunctions::randi_range(anger_min_ticks_, anger_max_ticks_));
    chase_ms_ = kChaseMaxMs;
    fleeing_ = false;
    attack_ticks_ = 0;
    repath_ticks_ = 0;
    chase_wait_ticks_ = 0;
    _abandon_route();
    _cancel_loot();
    push_busy(true);
    trace_say(String("hunts: player taken, gap ") + String::num(gap, 1));
    return true;
}

// Territory. A body out of its own place walks back to it, and the fight it was
// in has already been dropped by the policy. The route is re-asked when it runs
// out, on the same clock the chase uses, because a re-plan from the same cell
// comes back with the same answer.
void Goblin::_walk_home(int32_t ticks) {
    if (!has_home_ || !sim_.valid()) return;
    speed_state_ = "idle";
    repath_ticks_ -= ticks;
    if (job_ != 0 || repath_ticks_ > 0) return;
    if (!route_.empty()) return;
    repath_ticks_ = static_cast<int32_t>(
        UtilityFunctions::randi_range(kChaseRepathMin, kChaseRepathMax));
    walk_to(home_, goal_expansions_, goal_max_ms_);
}
