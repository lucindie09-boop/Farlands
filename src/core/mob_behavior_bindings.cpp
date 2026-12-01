#include "core/mob_behavior.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

#include "core/mob_behavior_internal.hpp"

// A mob's `behavior`: which profile a body runs, with this mob's own changes to
// it. It is read from `data/mobs.json` -- where the mob's health, damage and
// speed already live -- because that file describes the BODY, and a profile is
// one of the body's facts. `data/behaviors.json` is therefore a library of
// profiles with no bodies in it, and a profile nothing names is a combination
// nothing runs yet.
//
// A shared profile is the point of the axes -- a pack of five wolves is one
// profile -- so a mob that states nothing but `"behavior": "wolf_pack"` costs one
// copy of the strings and nothing else. A mob that DOES state an override gets a
// resolved copy of its own, named after itself, so `BehaviorSet::profile("wolf")`
// answers the whole thing a body runs and `profile("wolf_pack")` still answers
// the shared one it came from.

namespace VoxelEngine {
namespace behavior_detail {

bool read_mob_behavior(const std::string& name, const JsonValue& mob, BehaviorSet& out,
                       std::string* error) {
    const std::string where = "mob \"" + name + "\": ";
    const JsonValue* behavior = mob.member("behavior");
    // A mob with no `behavior` runs the profile named after it, or the built-in
    // defaults -- the fallback `BehaviorSet::for_mob` has always had.
    if (behavior == nullptr) return true;

    std::string profile_name;
    const JsonValue* overrides = nullptr;
    if (behavior->is_string()) {
        profile_name = behavior->as_string();
    } else if (behavior->is_object()) {
        // `{"profile": "wolf_pack", "reach": 1.7}`: the name, then this mob's own
        // fields by the same dotted paths an override has always used.
        const JsonValue* profile = behavior->member("profile");
        if (profile == nullptr || !profile->is_string()) {
            if (error != nullptr) *error = where + "\"behavior\" needs a \"profile\" name";
            return false;
        }
        profile_name = profile->as_string();
        overrides = behavior;
    } else {
        if (error != nullptr) {
            *error = where + "\"behavior\" is a profile name or {\"profile\": ...}";
        }
        return false;
    }

    const BehaviorProfile* shared = out.profile(profile_name);
    if (shared == nullptr) {
        // An unresolved reference: the profile this mob names is not in the
        // behaviours file, and a body with no profile is a body with no behaviour.
        if (error != nullptr) {
            *error = where + "\"behavior\": \"" + profile_name +
                     "\" is not a profile data/behaviors.json defines";
        }
        return false;
    }
    if (overrides != nullptr) {
        BehaviorProfile resolved = *shared;
        resolved.name = name;
        bool stated = false;
        for (const auto& [path, value] : overrides->members()) {
            // `{"profile": "goblin_pack"}` with nothing else is the long spelling of
            // `"goblin_pack"`: an object that states no field of its own is not an
            // override, and must not make a copy that then shadows (or fails to
            // shadow) a profile of the same name.
            if (path == "profile") continue;
            if (!path.empty() && path[0] == '_') continue;
            stated = true;
            std::string at = where;
            at += "override \"";
            at += path;
            at += "\": ";
            if (!apply_override(path, value, at, resolved, error)) return false;
        }
        if (stated) {
            const std::string at = "mob \"" + name + "\": ";
            if (!validate_profile(resolved, at, error)) return false;
            // A copy named after the mob is what a probe asks for by the mob's name,
            // so a profile already called that would be shadowed silently.
            if (out.profile(name) != nullptr) {
                if (error != nullptr) {
                    *error = where + "the resolved profile would shadow the profile named \"" +
                             name + "\"";
                }
                return false;
            }
            out.profiles.push_back(std::move(resolved));
            out.mobs.push_back(MobBehaviorBinding{name, name});
            return true;
        }
    }
    // No changes of its own: the shared profile is the body's behaviour, so the
    // binding names it rather than a copy that does not exist.
    out.mobs.push_back(MobBehaviorBinding{name, profile_name});
    return true;
}

bool read_mob_bindings(const std::string& text, BehaviorSet& out, std::string* error) {
    JsonValue root;
    std::string parse_error;
    // The same file, read a second time for the assignments: the messages are
    // `parse_mobs_json`'s own, so a caller sees one vocabulary for one document.
    if (!schematic::parse_json(text, root, &parse_error)) {
        if (error != nullptr) *error = "not JSON: " + parse_error;
        return false;
    }
    const JsonValue* mobs = root.is_object() ? root.member("mobs") : nullptr;
    if (mobs == nullptr || !mobs->is_object()) {
        if (error != nullptr) *error = "expected {\"mobs\": {...}}";
        return false;
    }
    for (const auto& [name, value] : mobs->members()) {
        if (!name.empty() && name[0] == '_') continue;  // a comment, like every data file here
        if (!read_mob_behavior(name, value, out, error)) return false;
    }
    return true;
}

} // namespace behavior_detail
} // namespace VoxelEngine
