#include "core/mob_behavior.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/mob_behavior_internal.hpp"

// The one field dispatcher: a profile object's members, a per-mob override and
// any dotted path in either all land here, so `"reach": 1.6` means one thing
// whether it is written in a shared profile or under a mob's own `overrides`.
//
// Every reader answers Unknown for a name that is not its own, so the dispatch
// order below is the whole table of what a behaviour field may be called; the
// message at the end is the only place that has to know the full list is
// exhausted.

namespace VoxelEngine {
namespace behavior_detail {

namespace {

enum class FieldResult : uint8_t { Unknown = 0, Applied, Failed };

std::string field_text(const std::string& where, const char* field) {
    return where + "\"" + field + "\"";
}

// The four axes, and the two masks that may be stated as a name or a list.
FieldResult read_axis_field(const std::string& name, const JsonValue& value,
                            const std::string& where, BehaviorProfile& out,
                            std::string* error) {
    if (name == "disposition") {
        const int32_t index = read_enum_name(value, kDispositionNames,
                                             count_of(kDispositionNames), where, "disposition",
                                             error);
        if (index < 0) return FieldResult::Failed;
        out.disposition = static_cast<Disposition>(index);
        return FieldResult::Applied;
    }
    if (name == "movement" || name == "group" || name == "territory") {
        const char* const* names = kMovementNames;
        size_t count = count_of(kMovementNames);
        if (name == "group") {
            names = kGroupNames;
            count = count_of(kGroupNames);
        } else if (name == "territory") {
            names = kTerritoryNames;
            count = count_of(kTerritoryNames);
        }
        const int32_t index = read_enum_name(value, names, count, where, name.c_str(), error);
        if (index < 0) return FieldResult::Failed;
        if (name == "movement") out.movement = static_cast<Movement>(index);
        else if (name == "group") out.group = static_cast<Grouping>(index);
        else out.territory = static_cast<Territory>(index);
        return FieldResult::Applied;
    }
    if (name == "activity") {
        uint8_t mask = 0;
        if (value.is_array()) {
            for (const JsonValue& item : value.items()) {
                const int32_t index = read_enum_name(item, kActivityNames,
                                                     count_of(kActivityNames), where, "activity",
                                                     error);
                if (index < 0) return FieldResult::Failed;
                const uint8_t bit = static_cast<uint8_t>(1u << index);
                if ((mask & bit) != 0) {
                    if (error != nullptr) {
                        *error = field_text(where, "activity") + " names a flag twice";
                    }
                    return FieldResult::Failed;
                }
                mask |= bit;
            }
        } else {
            const int32_t index = read_enum_name(value, kActivityNames,
                                                 count_of(kActivityNames), where, "activity",
                                                 error);
            if (index < 0) return FieldResult::Failed;
            mask = static_cast<uint8_t>(1u << index);
        }
        out.activity = mask;
        return FieldResult::Applied;
    }
    if (name == "suppressed_by" || name == "hostility_suppressed_by") {
        const bool ok = read_suppressors(value, where, name.c_str(), out.suppressed_by, error);
        return ok ? FieldResult::Applied : FieldResult::Failed;
    }
    return FieldResult::Unknown;
}

// `reactions.flee.<field>`, and `enabled`, which is how a shared profile
// carries the numbers for the mob that actually flees.
FieldResult read_flee_field(const std::string& name, const JsonValue& value,
                            const std::string& where, BehaviorProfile& out, std::string* error) {
    if (name == "enabled") {
        if (!value.is_bool()) {
            if (error != nullptr) *error = field_text(where, "enabled") + " must be true or false";
            return FieldResult::Failed;
        }
        out.flee = value.as_bool();
        return FieldResult::Applied;
    }
    for (const FleeEntry& entry : kFleeFields) {
        if (name != entry.name) continue;
        float number = 0.0f;
        if (!read_number(value, where, entry.name, number, error)) return FieldResult::Failed;
        // Two thresholds are two answers to one question, and a file that says
        // both is almost always a half-finished edit: neither silently wins.
        // Only the two THRESHOLDS are a form -- a distance or a radius beside
        // one is the same answer said twice, not a second threshold.
        const uint8_t form = entry.field == FleeField::Fraction  ? kFleeFraction
                             : entry.field == FleeField::Health ? kFleeAbsolute
                                                               : 0;
        if (form != 0) {
            if (out.flee_form != 0 && out.flee_form != form) {
                if (error != nullptr) {
                    *error = where + "\"health\" and \"health_fraction\" are one threshold";
                }
                return FieldResult::Failed;
            }
            out.flee_form = form;
        }
        switch (entry.field) {
            case FleeField::Health: out.flee_health = number; break;
            case FleeField::Fraction: out.flee_fraction = number; break;
            case FleeField::Distance: out.flee_distance = number; break;
            case FleeField::Radius: out.flee_radius = number; break;
        }
        return FieldResult::Applied;
    }
    return FieldResult::Unknown;
}

// `reactions.<field>`: what a body answers a hit with.
FieldResult read_reaction_field(const std::string& name, const JsonValue& value,
                                const std::string& where, BehaviorProfile& out,
                                std::string* error) {
    if (name == "reactions") {
        if (!read_reactions_object(value, where, out, error)) return FieldResult::Failed;
        return FieldResult::Applied;
    }
    if (name == "retaliate" || name == "call_for_help" || name == "tame") {
        if (!value.is_bool()) {
            if (error != nullptr) *error = field_text(where, name.c_str()) + " must be true or false";
            return FieldResult::Failed;
        }
        if (name == "retaliate") out.retaliate = value.as_bool();
        else if (name == "call_for_help") out.call_for_help = value.as_bool();
        else out.tame = value.as_bool();
        return FieldResult::Applied;
    }
    if (name != "flee") return FieldResult::Unknown;
    if (value.is_bool()) {
        out.flee = value.as_bool();
        return FieldResult::Applied;
    }
    // A bare `"flee": { "health": 2 }` is a run-away that is on.
    if (!value.is_object()) {
        if (error != nullptr) *error = field_text(where, "flee") + " must be true or an object";
        return FieldResult::Failed;
    }
    out.flee = true;
    for (const auto& [key, item] : value.members()) {
        if (!key.empty() && key[0] == '_') continue;
        const FieldResult result = read_flee_field(key, item, where, out, error);
        if (result == FieldResult::Applied) continue;
        if (result == FieldResult::Unknown && error != nullptr) {
            std::string text = where;
            text += "\"";
            text += key;
            text += "\" is not a run-away field";
            *error = text;
        }
        return FieldResult::Failed;
    }
    return FieldResult::Applied;
}

// `feeding.<field>`: what turns a conditional hostile off, and whether it may
// be tamed. Both spellings of the suppression list are accepted.
FieldResult read_feeding_field(const std::string& name, const JsonValue& value,
                               const std::string& where, BehaviorProfile& out,
                               std::string* error) {
    if (name == "feeding") {
        if (!read_feeding_object(value, where, out, error)) return FieldResult::Failed;
        return FieldResult::Applied;
    }
    if (name == "suppressed_by" || name == "hostility_suppressed_by") {
        const bool ok = read_suppressors(value, where, name.c_str(), out.suppressed_by, error);
        return ok ? FieldResult::Applied : FieldResult::Failed;
    }
    if (name == "tame") {
        if (!value.is_bool()) {
            if (error != nullptr) *error = field_text(where, "tame") + " must be true or false";
            return FieldResult::Failed;
        }
        out.tame = value.as_bool();
        return FieldResult::Applied;
    }
    return FieldResult::Unknown;
}

// The two groups as whole objects, so `"reactions": {...}` in a profile and
// `"reactions.flee.health"` in an override are read by the same code.
bool read_group(const JsonValue& object, const std::string& where,
                FieldResult (*read)(const std::string&, const JsonValue&, const std::string&,
                                    BehaviorProfile&, std::string*),
                BehaviorProfile& out, std::string* error) {
    if (!object.is_object()) {
        if (error != nullptr) *error = where + "expected an object of behaviour fields";
        return false;
    }
    for (const auto& [name, value] : object.members()) {
        if (!name.empty() && name[0] == '_') continue;
        const FieldResult result = read(name, value, where, out, error);
        if (result == FieldResult::Applied) continue;
        if (result == FieldResult::Unknown) {
            if (error != nullptr) {
                std::string text = where;
                text += "\"";
                text += name;
                text += "\" is not a field of this group";
                *error = text;
            }
        }
        return false;
    }
    return true;
}

} // namespace

bool read_reactions_object(const JsonValue& object, const std::string& where, BehaviorProfile& out,
                           std::string* error) {
    return read_group(object, where, read_reaction_field, out, error);
}

bool read_feeding_object(const JsonValue& object, const std::string& where, BehaviorProfile& out,
                         std::string* error) {
    // `tame` and the two suppression spellings are what feeding may state, and
    // the walk is the group's own with its own reader: `"feeding": {"suppressed_by"
    // ["fed"]}` and `"feeding.suppressed_by"` then read a key identically.
    return read_group(object, where, read_feeding_field, out, error);
}

bool apply_override(const std::string& path, const JsonValue& value, const std::string& where,
                    BehaviorProfile& out, std::string* error) {
    const size_t dot = path.find('.');
    if (dot == std::string::npos) {
        for (const FloatField& field : kFloatFields) {
            if (path != field.name) continue;
            float number = 0.0f;
            if (!read_number(value, where, field.name, number, error)) return false;
            out.*(field.field) = number;
            return true;
        }
        for (const BoolField& field : kBoolFields) {
            if (path != field.name) continue;
            if (!value.is_bool()) {
                if (error != nullptr) {
                    *error = field_text(where, field.name) + " must be true or false";
                }
                return false;
            }
            out.*(field.field) = value.as_bool();
            return true;
        }
        if (read_axis_field(path, value, where, out, error) == FieldResult::Applied) return true;
        if (error != nullptr) *error = where + "\"" + path + "\" is not a behaviour field";
        return false;
    }
    const std::string head = path.substr(0, dot);
    const std::string rest = path.substr(dot + 1);
    if (head == "reactions") {
        const size_t inner = rest.find('.');
        if (inner == std::string::npos) {
            if (read_reaction_field(rest, value, where, out, error) == FieldResult::Applied) {
                return true;
            }
            if (error != nullptr) *error = where + "\"" + path + "\" is not a reaction";
            return false;
        }
        if (rest.substr(0, inner) != "flee") {
            if (error != nullptr) *error = where + "\"" + path + "\" is not a reaction group";
            return false;
        }
        const std::string leaf = rest.substr(inner + 1);
        if (read_flee_field(leaf, value, where, out, error) == FieldResult::Applied) return true;
        if (error != nullptr) *error = where + "\"" + path + "\" is not a run-away field";
        return false;
    }
    if (head == "feeding") {
        if (read_feeding_field(rest, value, where, out, error) == FieldResult::Applied) return true;
        if (error != nullptr) *error = where + "\"" + path + "\" is not a feeding field";
        return false;
    }
    if (error != nullptr) *error = where + "\"" + path + "\" is not a behaviour field";
    return false;
}

} // namespace behavior_detail
} // namespace VoxelEngine
