#ifndef FARLANDS_MOB_BEHAVIOR_INTERNAL_HPP
#define FARLANDS_MOB_BEHAVIOR_INTERNAL_HPP

// The field tables and reads the behaviour file's parser shares.
//
// A profile's scalar fields are read by NAME in three places -- the profile
// object, a per-mob override and the error that names the field -- so the names,
// the types and the fields they fill live in one table each rather than in three
// if-chains that could drift apart. The same table is what turns `"reach": 1.6`
// in an override into the profile's own reach.
//
// The enum name lists are positional on purpose: index 0 is the enum's 0, so
// `static_cast<Disposition>(index)` is the value the name means.
//
// Internal, but shared by more than the core: the five parser units
// (`mob_behavior_parse.cpp`, `mob_behavior_fields.cpp`,
// `mob_behavior_bindings.cpp`, `mob_behavior_validate.cpp`,
// `mob_behavior_load.cpp`) read it, and so does the client's mob-behavior
// binding, whose profile dictionary walks the same field tables rather than
// keeping a second list in step.

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/mob_behavior.hpp"
#include "schematic/minimal_json.hpp"

namespace VoxelEngine {
namespace behavior_detail {

using schematic::JsonValue;

struct FloatField {
    const char* name;
    float BehaviorProfile::*field;
};

struct BoolField {
    const char* name;
    bool BehaviorProfile::*field;
};

// The first `Suppressor` bit, so a name's index in `kSuppressorNames` becomes
// its bit without a second table to keep in step.
inline constexpr uint8_t kFirstSuppressor = static_cast<uint8_t>(Suppressor::Fed);

// The profile's own scalar fields: a threshold a policy reads is a number the
// file may state, so every one of them is here. The run-away's three numbers are
// NOT here: they live in one place, `reactions.flee`, so a threshold is stated
// once rather than in two spellings that could disagree.
inline constexpr FloatField kFloatFields[] = {
    {"reach", &BehaviorProfile::reach},
    {"reach_slack", &BehaviorProfile::reach_slack},
    {"stop_distance", &BehaviorProfile::stop_distance},
    {"close_gap", &BehaviorProfile::close_gap},
    {"press_rise", &BehaviorProfile::press_rise},
    {"aggro_range", &BehaviorProfile::aggro_range},
    {"leash", &BehaviorProfile::leash},
    {"call_radius", &BehaviorProfile::call_radius},
    {"home_radius", &BehaviorProfile::home_radius},
    {"guard_radius", &BehaviorProfile::guard_radius},
};

inline constexpr BoolField kBoolFields[] = {
    {"retaliate", &BehaviorProfile::retaliate},
    {"hunts", &BehaviorProfile::hunts},
    {"call_for_help", &BehaviorProfile::call_for_help},
    {"tame", &BehaviorProfile::tame},
};

// `reactions.flee` is either a boolean or an object; the object's own fields are
// read by these names, because `flee` is a group and not a number.
enum class FleeField : uint8_t { Health, Fraction, Distance, Radius };

struct FleeEntry {
    const char* name;
    FleeField field;
};

inline constexpr FleeEntry kFleeFields[] = {
    {"health", FleeField::Health},
    {"health_fraction", FleeField::Fraction},
    {"distance", FleeField::Distance},
    {"radius", FleeField::Radius},
};

inline constexpr const char* kDispositionNames[] = {"passive", "neutral", "conditional_hostile",
                                                    "hostile"};
inline constexpr const char* kMovementNames[] = {"ground", "flying", "swimming", "stationary"};
inline constexpr const char* kGroupNames[] = {"solo", "pack", "herd", "swarm"};
inline constexpr const char* kTerritoryNames[] = {"none", "home_radius", "guard_post"};
inline constexpr const char* kActivityNames[] = {"ambient", "pursuer", "looter"};
// What a `suppressed_by` entry may name, in the `Suppressor` bits' own order.
inline constexpr const char* kSuppressorNames[] = {"fed", "tamed"};

template <typename T, size_t N>
constexpr size_t count_of(const T (&)[N]) noexcept {
    return N;
}

// --- Reads ---------------------------------------------------------------------
// A number, whatever the file wrote (16 or 16.0). Present-but-wrong is an error,
// absent is the caller's default, which is what makes a new entry cheap without
// letting a typo read as a zero.
bool read_number(const JsonValue& value, const std::string& where, const char* field, float& out,
                 std::string* error);
bool read_float(const JsonValue& object, const char* name, const std::string& where, float& out,
                std::string* error);
bool read_bool(const JsonValue& object, const char* name, const std::string& where, bool& out,
               std::string* error);
// One name out of a positional list as its index; -1 (with `error` set) when the
// name is not one of them.
int32_t read_enum_name(const JsonValue& value, const char* const* names, size_t count,
                       const std::string& where, const char* field, std::string* error);
// A `suppressed_by` array of names as `Suppressor` bits.
bool read_suppressors(const JsonValue& value, const std::string& where, const char* field,
                      uint8_t& out, std::string* error);

// A profile object's own fields: every member through the one dispatcher below,
// so a profile and an override cannot read a field differently.
bool read_profile_fields(const JsonValue& object, const std::string& where,
                         BehaviorProfile& out, std::string* error);
// `reactions` and `feeding` as whole objects, for the profile reader.
bool read_reactions_object(const JsonValue& object, const std::string& where, BehaviorProfile& out,
                           std::string* error);
bool read_feeding_object(const JsonValue& object, const std::string& where, BehaviorProfile& out,
                         std::string* error);

// One override by dotted path: `reach`, `reactions.flee.health`, `activity`.
bool apply_override(const std::string& path, const JsonValue& value, const std::string& where,
                    BehaviorProfile& out, std::string* error);

// A mob's own `behavior`: the profile it runs and this mob's own changes to it.
// Read from `data/mobs.json`, where the body is described, and resolved against
// the profiles already staged from `data/behaviors.json`.
bool read_mob_behavior(const std::string& name, const JsonValue& mob, BehaviorSet& out,
                       std::string* error);
// Every `behavior` in a {"mobs": {...}} document. A mob that states none runs the
// profile named after it, which is `BehaviorSet::for_mob`'s own fallback.
bool read_mob_bindings(const std::string& text, BehaviorSet& out, std::string* error);

// The ranges that make a profile a body: a reach of zero is a body that can only
// be hit, a negative run-away is arithmetic that runs toward the fight.
bool validate_profile(const BehaviorProfile& profile, const std::string& where,
                      std::string* error);

// The built-in set: the goblin's own numbers, which is what a build with no
// behaviours file runs and what every field of a profile defaults to.
BehaviorSet builtin_set();

} // namespace behavior_detail
} // namespace VoxelEngine

#endif // FARLANDS_MOB_BEHAVIOR_INTERNAL_HPP
