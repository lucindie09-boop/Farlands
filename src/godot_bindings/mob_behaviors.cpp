#include "godot_bindings/mob_behaviors.hpp"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/core/error_macros.hpp>

#include <cstdint>
#include <string>

#include "core/mob_attributes.hpp"
#include "core/mob_behavior.hpp"
#include "core/mob_behavior_internal.hpp"

using namespace godot;
using namespace VoxelEngine;

// The file read and the Dictionary translation, and nothing else: every rule the
// behaviour file has is in `src/core/mob_behavior*`, which the test binary links
// without Godot.
//
// The two statics are `std::string` and an integer: a godot-cpp object at
// namespace scope would run its constructor before the interface table exists
// (AGENTS.md), and a function-local static of a `String` has the same problem
// the first time it is built inside a DLL load.

namespace {

// The last error's text, as std, and the success count. Both are function-local
// statics built on first use, so nothing runs at DLL load.
std::string& error_text() {
    static std::string text;
    return text;
}

int64_t& load_count() {
    static int64_t count = 0;
    return count;
}

// The profile vocabulary is the core's ONE field table (`core/mob_behavior_internal.hpp`),
// not a second copy: the enum names, the activity and suppressor bits, and every scalar
// field a profile may state, so a field added there cannot be missing here. Only the
// decision's own mode names are local, because nothing in the core names a mode.
const char* const kModeNames[] = {"idle", "pursue", "fight", "flee", "home"};

template <typename T, size_t N>
constexpr size_t count_of(const T (&)[N]) noexcept {
    return N;
}

String read_file(const String& path, bool& missing) {
    missing = false;
    const Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ);
    if (file.is_null()) {
        missing = true;
        return String();
    }
    return file->get_as_text();
}

// The file's own text, as the core reads it: the parse is on bytes, not on a
// `String`, so a file is converted once here.
std::string as_std(const String& text) {
    return std::string(text.utf8().get_data());
}

Array suppressor_names(uint8_t bits) {
    Array names;
    for (size_t i = 0; i < count_of(VoxelEngine::behavior_detail::kSuppressorNames); ++i) {
        if ((bits & (1u << i)) != 0) names.push_back(VoxelEngine::behavior_detail::kSuppressorNames[i]);
    }
    return names;
}

Array activity_names(uint8_t mask) {
    Array names;
    for (size_t i = 0; i < count_of(VoxelEngine::behavior_detail::kActivityNames); ++i) {
        if ((mask & (1u << i)) != 0) names.push_back(VoxelEngine::behavior_detail::kActivityNames[i]);
    }
    return names;
}

Dictionary profile_dictionary(const BehaviorProfile& profile) {
    Dictionary out;
    out["name"] = String(profile.name.c_str());
    out["disposition"] = VoxelEngine::behavior_detail::kDispositionNames[static_cast<int>(profile.disposition)];
    out["movement"] = VoxelEngine::behavior_detail::kMovementNames[static_cast<int>(profile.movement)];
    out["group"] = VoxelEngine::behavior_detail::kGroupNames[static_cast<int>(profile.group)];
    out["territory"] = VoxelEngine::behavior_detail::kTerritoryNames[static_cast<int>(profile.territory)];
    out["activity"] = activity_names(profile.activity);
    out["suppressed_by"] = suppressor_names(profile.suppressed_by);
    // Every scalar field a profile may state, from the core's one field table: a field
    // added to `kFloatFields` or `kBoolFields` is exported here without an edit.
    for (const VoxelEngine::behavior_detail::FloatField& field :
         VoxelEngine::behavior_detail::kFloatFields) {
        out[field.name] = profile.*(field.field);
    }
    Dictionary reactions;
    // The three reaction flags nest under `reactions`, the spelling the schema and the
    // probes read (the file accepts a bare `retaliate` as well, which is an alias in
    // the parser, not a second export).
    for (const VoxelEngine::behavior_detail::BoolField& field :
         VoxelEngine::behavior_detail::kBoolFields) {
        reactions[field.name] = profile.*(field.field);
    }

    Dictionary flee;
    flee["enabled"] = profile.flee;
    flee["health"] = profile.flee_health;
    flee["health_fraction"] = profile.flee_fraction;
    flee["distance"] = profile.flee_distance;
    flee["radius"] = profile.flee_radius;
    reactions["flee"] = flee;
    out["reactions"] = reactions;
    return out;
}

float number(const Dictionary& state, const char* key) {
    return static_cast<float>(static_cast<double>(state.get(key, 0.0)));
}

bool flag(const Dictionary& state, const char* key) {
    return static_cast<bool>(state.get(key, false));
}

BehaviorState read_state(const Dictionary& state) {
    BehaviorState out;
    out.health = number(state, "health");
    out.max_health = number(state, "max_health");
    out.follow_range = number(state, "follow_range");
    out.has_target = flag(state, "has_target");
    out.target_dead = flag(state, "target_dead");
    out.sees = flag(state, "sees");
    out.wet = flag(state, "wet");
    out.has_route = flag(state, "has_route");
    out.gap = number(state, "gap");
    out.away = number(state, "away");
    out.dy = number(state, "dy");
    out.home_distance = number(state, "home_distance");
    out.has_home = flag(state, "has_home");
    out.was_in_reach = flag(state, "was_in_reach");
    out.anger_ticks = static_cast<int32_t>(static_cast<int64_t>(state.get("anger_ticks", 0)));
    out.provoked = flag(state, "provoked");
    uint8_t suppressors = 0;
    if (flag(state, "fed")) suppressors = static_cast<uint8_t>(suppressors | (1u << 0));
    if (flag(state, "tamed")) suppressors = static_cast<uint8_t>(suppressors | (1u << 1));
    out.suppressors = suppressors;
    return out;
}

} // namespace

bool MobBehaviors::load(const String& mobs_path, const String& behaviors_path) {
    error_text().clear();
    bool missing = false;
    const String mobs_text = read_file(mobs_path, missing);
    if (missing) {
        error_text() = "mobs file is missing: every body keeps its own numbers";
        return false;
    }
    const String behaviors_text = read_file(behaviors_path, missing);
    // An absent behaviours file is the built-in set, not a failure: a build with
    // no behaviours.json is a goblin, and that is what `stage` does with an
    // empty string.
    std::string error;
    if (!load_mob_config(as_std(mobs_text), missing ? std::string() : as_std(behaviors_text),
                         &error)) {
        error_text() = error;
        WARN_PRINT(String("mobs/behaviors: ") + String(error.c_str()));
        return false;
    }
    // A body the pair leaves with NO behaviour resolves to the built-in goblin, which
    // is the documented fallback for a build with no behaviours file and the wrong
    // answer for a shipped one whose entry lost its `behavior`. Said once per such
    // body, because a silent fallback is the state this whole file exists to end.
    const PackedStringArray unprofiled = unprofiled_names();
    for (int64_t i = 0; i < unprofiled.size(); ++i) {
        const String& name = unprofiled[i];
        WARN_PRINT(String("mobs.json: \"") + name +
                   "\" states no behavior and no profile is named after it: it runs the "
                   "built-in goblin");
    }
    ++load_count();
    return true;
}

PackedStringArray MobBehaviors::unprofiled_names() {
    PackedStringArray names;
    const BehaviorSet& active = BehaviorRegistry::get_instance().active();
    for (const MobAttributes& mob : MobRegistry::get_instance().all()) {
        if (active.for_mob(mob.name) != nullptr) continue;
        names.push_back(String(mob.name.c_str()));
    }
    return names;
}

String MobBehaviors::last_error() {
    return String(error_text().c_str());
}

int64_t MobBehaviors::reloads() {
    return load_count();
}

void MobBehaviors::reset_to_builtin() {
    BehaviorRegistry::get_instance().reset_to_builtin();
    error_text().clear();
}

Array MobBehaviors::profile_names() {
    Array names;
    for (const BehaviorProfile& profile : BehaviorRegistry::get_instance().active().profiles) {
        names.push_back(String(profile.name.c_str()));
    }
    return names;
}

Array MobBehaviors::mob_names() {
    Array names;
    for (const MobBehaviorBinding& binding : BehaviorRegistry::get_instance().active().mobs) {
        names.push_back(String(binding.mob.c_str()));
    }
    return names;
}

Dictionary MobBehaviors::profile(const String& name) {
    const BehaviorProfile* found =
        BehaviorRegistry::get_instance().find(std::string(name.utf8().get_data()));
    if (found == nullptr) return Dictionary();
    return profile_dictionary(*found);
}

Dictionary MobBehaviors::for_mob(const String& mob) {
    const BehaviorProfile* found =
        BehaviorRegistry::get_instance().for_mob(std::string(mob.utf8().get_data()));
    if (found == nullptr) return Dictionary();
    return profile_dictionary(*found);
}

Dictionary MobBehaviors::decide(const String& profile, const Dictionary& state) {
    const BehaviorProfile* found =
        BehaviorRegistry::get_instance().find(std::string(profile.utf8().get_data()));
    if (found == nullptr) return Dictionary();
    const BehaviorDecision decision = BehaviorPolicy::decide(*found, read_state(state));
    Dictionary out;
    out["mode"] = kModeNames[static_cast<int>(decision.mode)];
    out["may_target"] = decision.may_target;
    out["suppressed"] = decision.suppressed;
    out["give_up"] = decision.give_up;
    out["flee"] = decision.flee;
    out["in_reach"] = decision.in_reach;
    out["press"] = decision.press;
    out["wander"] = decision.ambient.wander;
    out["loot"] = decision.ambient.loot;
    out["home"] = decision.home;
    out["shout"] = decision.ambient.shout;
    out["leash"] = decision.leash;
    out["flee_at"] = decision.flee_at;
    return out;
}

void MobBehaviors::_bind_methods() {
    ClassDB::bind_static_method("MobBehaviors", D_METHOD("load", "mobs_path", "behaviors_path"),
                                &MobBehaviors::load);
    ClassDB::bind_static_method("MobBehaviors", D_METHOD("last_error"), &MobBehaviors::last_error);
    ClassDB::bind_static_method("MobBehaviors", D_METHOD("reloads"), &MobBehaviors::reloads);
    ClassDB::bind_static_method("MobBehaviors", D_METHOD("reset_to_builtin"),
                                &MobBehaviors::reset_to_builtin);
    ClassDB::bind_static_method("MobBehaviors", D_METHOD("profile_names"),
                                &MobBehaviors::profile_names);
    ClassDB::bind_static_method("MobBehaviors", D_METHOD("mob_names"), &MobBehaviors::mob_names);
    ClassDB::bind_static_method("MobBehaviors", D_METHOD("profile", "name"),
                                &MobBehaviors::profile);
    ClassDB::bind_static_method("MobBehaviors", D_METHOD("for_mob", "mob"),
                                &MobBehaviors::for_mob);
    ClassDB::bind_static_method("MobBehaviors", D_METHOD("unprofiled_names"),
                                &MobBehaviors::unprofiled_names);
    ClassDB::bind_static_method("MobBehaviors", D_METHOD("decide", "profile", "state"),
                                &MobBehaviors::decide);
}
