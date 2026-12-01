#include "core/mob_behavior.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

#include "core/mob_behavior_internal.hpp"

// The `mobs` map: which profile a body runs, with this mob's own changes to it.
//
// A shared profile is the point of the axes -- a pack of five wolves is one
// profile -- so a mob that states nothing but `"behavior": "wolf_pack"` costs one
// copy of the strings and nothing else. A mob that DOES state an override gets a
// resolved copy of its own, named after itself, so `BehaviorSet::profile("wolf")`
// answers the whole thing a body runs and `profile("wolf_pack")` still answers
// the shared one it came from.

namespace VoxelEngine {
namespace behavior_detail {

bool read_mob_entry(const std::string& name, const JsonValue& value, const std::string& where,
                    BehaviorSet& out, std::string* error) {
    std::string profile_name;
    const JsonValue* overrides = nullptr;
    if (value.is_string()) {
        profile_name = value.as_string();
    } else if (value.is_object()) {
        const JsonValue* behavior = value.member("behavior");
        if (behavior == nullptr || !behavior->is_string()) {
            if (error != nullptr) *error = where + "\"behavior\" is required, as a profile name";
            return false;
        }
        profile_name = behavior->as_string();
        overrides = value.member("overrides");
        if (overrides != nullptr && !overrides->is_object()) {
            if (error != nullptr) *error = where + "\"overrides\" must be an object";
            return false;
        }
    } else {
        if (error != nullptr) *error = where + "expected a profile name or {\"behavior\": ...}";
        return false;
    }
    const BehaviorProfile* shared = out.profile(profile_name);
    if (shared == nullptr) {
        // An unresolved reference: the profile this mob names is not in this
        // file, and a body with no profile is a body with no behaviour.
        if (error != nullptr) {
            *error = where + "\"" + profile_name + "\" is not a profile this file defines";
        }
        return false;
    }
    if (overrides != nullptr) {
        BehaviorProfile resolved = *shared;
        resolved.name = name;
        for (const auto& [path, override] : overrides->members()) {
            if (!path.empty() && path[0] == '_') continue;
            std::string at = where;
            at += "override \"";
            at += path;
            at += "\": ";
            if (!apply_override(path, override, at, resolved, error)) return false;
        }
        const std::string at = "mob \"" + name + "\": ";
        if (!validate_profile(resolved, at, error)) return false;
        // A copy named after the mob is what a probe asks for by the mob's name,
        // so a profile already called that would be shadowed silently.
        if (out.profile(name) != nullptr) {
            if (error != nullptr) {
                *error = where + "the resolved profile would shadow the profile named \"" + name +
                         "\"";
            }
            return false;
        }
        out.profiles.push_back(std::move(resolved));
        out.mobs.push_back(MobBehaviorBinding{name, name});
        return true;
    }
    // No overrides: the shared profile is the body's behaviour, so the binding
    // names it rather than a copy that does not exist.
    out.mobs.push_back(MobBehaviorBinding{name, profile_name});
    return true;
}

bool read_mobs_map(const JsonValue& root, BehaviorSet& out, std::string* error) {
    const JsonValue* mobs = root.is_object() ? root.member("mobs") : nullptr;
    // A file of profiles and no bindings is every profile by its own name, which
    // is what `BehaviorSet::for_mob` falls back to.
    if (mobs == nullptr) return true;
    if (!mobs->is_object()) {
        if (error != nullptr) *error = "behaviors.json: \"mobs\" must be an object";
        return false;
    }
    for (const auto& [name, value] : mobs->members()) {
        if (!name.empty() && name[0] == '_') continue;
        const std::string where = "mob \"" + name + "\": ";
        if (!read_mob_entry(name, value, where, out, error)) return false;
    }
    return true;
}

} // namespace behavior_detail
} // namespace VoxelEngine
