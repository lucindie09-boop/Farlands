#include "core/mob_behavior.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

#include "core/mob_behavior_internal.hpp"

// The profile document's reader: the scalar and name reads, the profile's own
// fields through the one dispatcher in `mob_behavior_fields.cpp`, and the
// document.
//
// Nothing here commits: `parse_behaviors_json` fills the set it is handed, and
// the loader only swaps that in once BOTH files have parsed and validated.

namespace VoxelEngine {
namespace behavior_detail {

namespace {

std::string field_text(const std::string& where, const char* field) {
    return where + "\"" + field + "\"";
}

} // namespace

bool read_number(const JsonValue& value, const std::string& where, const char* field, float& out,
                 std::string* error) {
    if (!value.is_number()) {
        if (error != nullptr) *error = field_text(where, field) + " must be a number";
        return false;
    }
    out = static_cast<float>(value.as_number());
    return true;
}

bool read_float(const JsonValue& object, const char* name, const std::string& where, float& out,
                std::string* error) {
    const JsonValue* value = object.member(name);
    if (value == nullptr) return true;
    return read_number(*value, where, name, out, error);
}

bool read_bool(const JsonValue& object, const char* name, const std::string& where, bool& out,
               std::string* error) {
    const JsonValue* value = object.member(name);
    if (value == nullptr) return true;
    if (!value->is_bool()) {
        if (error != nullptr) *error = field_text(where, name) + " must be true or false";
        return false;
    }
    out = value->as_bool();
    return true;
}

int32_t read_enum_name(const JsonValue& value, const char* const* names, size_t count,
                       const std::string& where, const char* field, std::string* error) {
    if (!value.is_string()) {
        if (error != nullptr) *error = field_text(where, field) + " must be a string";
        return -1;
    }
    const std::string& said = value.as_string();
    for (size_t i = 0; i < count; ++i) {
        if (said == names[i]) return static_cast<int32_t>(i);
    }
    // The list is the answer: a name that is not one of them is a typo, and "not
    // a disposition" is not something a hand-edited file can act on.
    std::string allowed;
    for (size_t i = 0; i < count; ++i) {
        if (!allowed.empty()) allowed += ", ";
        allowed += names[i];
    }
    if (error != nullptr) {
        *error = field_text(where, field) + " is \"" + said + "\", not one of " + allowed;
    }
    return -1;
}

bool read_suppressors(const JsonValue& value, const std::string& where, const char* field,
                      uint8_t& out, std::string* error) {
    if (!value.is_array()) {
        if (error != nullptr) *error = field_text(where, field) + " must be an array of names";
        return false;
    }
    uint8_t bits = 0;
    for (const JsonValue& item : value.items()) {
        const int32_t index = read_enum_name(item, kSuppressorNames, count_of(kSuppressorNames),
                                             where, field, error);
        if (index < 0) return false;
        const uint8_t bit = static_cast<uint8_t>(kFirstSuppressor << index);
        // The same name twice is a duplicate, and a duplicate is what a
        // hand-edited file almost always means as an edit that did not land.
        if ((bits & bit) != 0) {
            if (error != nullptr) *error = field_text(where, field) + " names a flag twice";
            return false;
        }
        bits |= bit;
    }
    out = bits;
    return true;
}

bool read_profile_fields(const JsonValue& object, const std::string& where, BehaviorProfile& out,
                         std::string* error) {
    if (!object.is_object()) {
        if (error != nullptr) *error = where + "expected an object of behaviour fields";
        return false;
    }
    for (const auto& [name, value] : object.members()) {
        if (!name.empty() && name[0] == '_') continue;  // a comment, like every data file here
        if (name == "reactions") {
            if (!read_reactions_object(value, where + "reactions: ", out, error)) return false;
            continue;
        }
        if (name == "feeding") {
            if (!read_feeding_object(value, where + "feeding: ", out, error)) return false;
            continue;
        }
        if (!apply_override(name, value, where, out, error)) return false;
    }
    // A profile with no disposition is not a behaviour: it is a body with no
    // answer to the only question the policy asks first.
    if (object.member("disposition") == nullptr) {
        if (error != nullptr) *error = field_text(where, "disposition") + " is required";
        return false;
    }
    return true;
}

} // namespace behavior_detail

bool parse_behaviors_json(const std::string& text, BehaviorSet& out, std::string* error) {
    behavior_detail::JsonValue root;
    std::string parse_error;
    if (!schematic::parse_json(text, root, &parse_error)) {
        if (error != nullptr) *error = "behaviors.json is not JSON: " + parse_error;
        return false;
    }
    const behavior_detail::JsonValue* profiles =
        root.is_object() ? root.member("profiles") : nullptr;
    if (profiles == nullptr || !profiles->is_object()) {
        if (error != nullptr) *error = "behaviors.json: expected {\"profiles\": {...}}";
        return false;
    }
    BehaviorSet parsed;
    parsed.profiles.reserve(profiles->members().size());
    for (const auto& [name, value] : profiles->members()) {
        if (!name.empty() && name[0] == '_') continue;  // a comment, like every data file here
        BehaviorProfile profile;
        profile.name = name;
        const std::string where = "profile \"" + name + "\": ";
        if (!behavior_detail::read_profile_fields(value, where, profile, error)) return false;
        if (!behavior_detail::validate_profile(profile, where, error)) return false;
        parsed.profiles.push_back(std::move(profile));
    }
    // The bindings are the MOB's, so they live in data/mobs.json beside the body
    // they belong to. A `mobs` map left here is refused rather than ignored: a
    // silent no-op is a file whose author believes it assigns behaviour.
    if (root.member("mobs") != nullptr) {
        if (error != nullptr) {
            *error = "behaviors.json: \"mobs\" moved to data/mobs.json -- each mob states its "
                     "own \"behavior\" there";
        }
        return false;
    }
    // Only on success: a file that failed to parse is a mistake to fix, not a
    // reason for every body in the game to lose its behaviour.
    out = std::move(parsed);
    return true;
}

} // namespace VoxelEngine
