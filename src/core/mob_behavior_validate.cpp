#include "core/mob_behavior.hpp"

#include <cstdint>
#include <string>
#include <utility>

#include "core/mob_behavior_internal.hpp"

// The ranges that make a profile a body, and the built-in set.
//
// A field a file may state is a field a file may put a nonsense value in, so
// every number a decision reads is range-checked here rather than at use: a
// negative leash is a chase that ends before it starts, and a passive body that
// retaliates is two axes that disagree about the same hit.

namespace VoxelEngine {
namespace behavior_detail {

namespace {

// A field that is not a body, with the reason: the message names the field,
// because a data file is edited by hand and "behaviors.json is bad" is not an
// answer to a type that says ten.
bool refuse(std::string* error, const std::string& where, const char* field, const char* why) {
    if (error != nullptr) *error = where + "\"" + field + "\" " + why;
    return false;
}

} // namespace

bool validate_profile(const BehaviorProfile& profile, const std::string& where,
                      std::string* error) {
    if (profile.reach <= 0.0f) return refuse(error, where, "reach", "must be above zero");
    if (profile.reach_slack < 0.0f) return refuse(error, where, "reach_slack", "cannot be negative");
    if (profile.stop_distance < 0.0f) {
        return refuse(error, where, "stop_distance", "cannot be negative");
    }
    if (profile.stop_distance > profile.reach) {
        return refuse(error, where, "stop_distance", "cannot be past the reach");
    }
    if (profile.close_gap < 0.0f) return refuse(error, where, "close_gap", "cannot be negative");
    if (profile.press_rise < 0.0f) return refuse(error, where, "press_rise", "cannot be negative");
    if (profile.aggro_range <= 0.0f) return refuse(error, where, "aggro_range", "must be above zero");
    if (profile.leash < 0.0f) return refuse(error, where, "leash", "cannot be negative");
    if (profile.call_radius < 0.0f) return refuse(error, where, "call_radius", "cannot be negative");
    // The threshold, in the units the form the file stated is: a share has to be
    // a share, and an absolute one has to be above zero -- a body that runs at
    // zero health is a body that fights to the death and says it runs.
    if (profile.flee_form == kFleeFraction) {
        if (profile.flee_fraction <= 0.0f || profile.flee_fraction > 1.0f) {
            return refuse(error, where, "health_fraction", "must be between 0 and 1");
        }
    } else if (profile.flee_health < 0.0f) {
        return refuse(error, where, "health", "cannot be negative");
    }
    if (profile.flee && profile.flee_form != kFleeFraction && profile.flee_health <= 0.0f) {
        return refuse(error, where, "flee", "needs a threshold (\"health\" or \"health_fraction\")");
    }
    if (profile.flee && profile.flee_distance <= 0.0f) {
        return refuse(error, where, "flee_distance", "must be above zero");
    }
    if (profile.flee && profile.flee_radius < 0.0f) {
        return refuse(error, where, "flee_radius", "cannot be negative");
    }
    if (profile.territory == Territory::HomeRadius && profile.home_radius <= 0.0f) {
        return refuse(error, where, "home_radius", "is required by \"territory\": \"home_radius\"");
    }
    if (profile.territory == Territory::GuardPost && profile.guard_radius <= 0.0f) {
        return refuse(error, where, "guard_radius", "is required by \"territory\": \"guard_post\"");
    }
    // The axes that contradict each other: a passive body has nothing to
    // retaliate with, and only a conditional hostility has anything to suppress.
    if (profile.disposition == Disposition::Passive && profile.retaliate) {
        return refuse(error, where, "retaliate", "cannot be true for a passive body");
    }
    if (profile.disposition == Disposition::Passive &&
        has_activity(profile.activity, Activity::Pursuit)) {
        return refuse(error, where, "activity", "cannot pursue for a passive body");
    }
    if (profile.disposition != Disposition::ConditionalHostile && profile.suppressed_by != 0) {
        return refuse(error, where, "suppressed_by",
                      "only applies to a conditional hostile body");
    }
    // Hunting is the acquisition half: a body that may not take a target without being hit has
    // nothing to hunt WITH, and would sit at its aggro range doing nothing.
    if (profile.hunts && (profile.disposition == Disposition::Passive ||
                          profile.disposition == Disposition::Neutral)) {
        return refuse(error, where, "hunts", "needs a hostile disposition");
    }
    return true;
}

BehaviorSet builtin_set() {
    BehaviorSet set;
    // Every field the struct's own default: the goblin's numbers, which is why
    // a profile that states only its disposition is a wolf-shaped goblin and not
    // a body with no numbers.
    BehaviorProfile goblin;
    goblin.name = "goblin";
    set.profiles.push_back(std::move(goblin));
    set.mobs.push_back(MobBehaviorBinding{"goblin", "goblin"});
    return set;
}

} // namespace behavior_detail
} // namespace VoxelEngine
