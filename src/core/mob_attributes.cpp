#include "core/mob_attributes.hpp"

#include "schematic/minimal_json.hpp"

#include <cmath>
#include <string>
#include <utility>

namespace VoxelEngine {

namespace {

using schematic::JsonValue;

// A field the file may leave out: absent keeps the struct's default, present must be
// a number. That is what makes a new entry cheap (it states what it is) without
// letting a typo read as a zero.
bool read_float(const JsonValue& mob, const char* field, const std::string& where, float& out,
                std::string* error) {
    const JsonValue* value = mob.member(field);
    if (value == nullptr) return true;
    if (!value->is_number()) {
        if (error != nullptr) *error = where + ": \"" + field + "\" must be a number";
        return false;
    }
    out = static_cast<float>(value->as_number());
    return true;
}

// [min, max] or {"min": m, "max": n}: the two spellings a window takes here, the same
// ones the loot table's rolls accept, because a hand-written file wants the pair and
// an exported one wants the object.
bool read_window(const JsonValue& mob, const std::string& where, MobAttributes& out,
                 std::string* error) {
    const JsonValue* value = mob.member("anger_window");
    if (value == nullptr) return true;
    auto as_int = [](const JsonValue& number) {
        return static_cast<int32_t>(std::llround(number.as_number()));
    };
    if (value->is_array() && value->items().size() == 2) {
        out.anger_min_ticks = as_int(value->items()[0]);
        out.anger_max_ticks = as_int(value->items()[1]);
    } else if (value->is_object() && value->member("min") != nullptr &&
               value->member("max") != nullptr) {
        out.anger_min_ticks = as_int(*value->member("min"));
        out.anger_max_ticks = as_int(*value->member("max"));
    } else {
        if (error != nullptr) *error = where + ": \"anger_window\" must be a [min, max] pair";
        return false;
    }
    return true;
}

// The attributes, by name: ONE table drives the reads and the unknown-key check,
// so an attribute added here is a field the file may state, and a key that is not
// in the table is refused rather than ignored. The refusal is the point -- a
// misspelt `behavior` would otherwise leave the body on the built-in profile and
// the file would still load green. `behavior` and `anger_window` are the two keys
// that are not floats: the first is the behaviour profile's (read from the same
// text by `MobBehaviors::load`), the second is a pair, and the third names an item.
struct FloatAttribute {
    const char* name;
    float MobAttributes::*field;
};

constexpr FloatAttribute kFloatAttributes[] = {
    {"health", &MobAttributes::health},
    {"damage", &MobAttributes::damage},
    {"speed", &MobAttributes::speed},
    {"follow_range", &MobAttributes::follow_range},
    {"alert_box", &MobAttributes::alert_box},
    {"height", &MobAttributes::height},
    {"step_height", &MobAttributes::step_height},
    {"safe_fall_distance", &MobAttributes::safe_fall_distance},
    {"fall_damage_multiplier", &MobAttributes::fall_damage_multiplier},
    {"armor", &MobAttributes::armor},
    {"knockback_resistance", &MobAttributes::knockback_resistance},
    {"offhand_chance", &MobAttributes::offhand_chance},
};

// The keys of a mob's entry that are not float attributes: the behaviour profile's
// own (read from the same text by `MobBehaviors::load`), the anger window's pair and
// the offhand item's name. With the table above, this is every key the file may state.
constexpr const char* kOtherMobKeys[] = {"behavior", "anger_window", "offhand_item", "kicks"};

bool is_known_mob_key(const std::string& key) {
    for (const char* other : kOtherMobKeys) {
        if (key == other) return true;
    }
    for (const FloatAttribute& attribute : kFloatAttributes) {
        if (key == attribute.name) return true;
    }
    return false;
}

bool read_mob(const std::string& name, const JsonValue& value, MobAttributes& out,
              std::string* error) {
    const std::string where = "mob \"" + name + "\": ";
    if (!value.is_object()) {
        if (error != nullptr) *error = where + "expected an object of attributes";
        return false;
    }
    for (const auto& entry : value.members()) {
        const std::string& key = entry.first;
        if (!key.empty() && key[0] == '_') continue;  // a comment, like every data file here
        if (is_known_mob_key(key)) continue;
        if (error != nullptr) {
            *error = where;
            *error += "\"";
            *error += key;
            *error += "\" is not a mob field";
        }
        return false;
    }
    out.name = name;
    for (const FloatAttribute& attribute : kFloatAttributes) {
        if (!read_float(value, attribute.name, where, out.*(attribute.field), error)) return false;
    }
    if (!read_window(value, where, out, error)) return false;
    if (const JsonValue* offhand = value.member("offhand_item"); offhand != nullptr) {
        if (!offhand->is_string()) {
            if (error != nullptr) *error = where + ": \"offhand_item\" must be an item name";
            return false;
        }
        out.offhand_item = offhand->as_string();
    }
    if (const JsonValue* kicks = value.member("kicks"); kicks != nullptr) {
        if (!kicks->is_bool()) {
            if (error != nullptr) *error = where + ": \"kicks\" must be true or false";
            return false;
        }
        out.kicks = kicks->as_bool();
    }

    // The ranges that make a body rather than a number: no health at all is a corpse
    // that was never alive, a negative blow heals, and a window that runs backwards is
    // a chase nobody can end.
    if (out.health <= 0.0f) {
        if (error != nullptr) *error = where + "\"health\" must be above zero";
        return false;
    }
    if (out.damage < 0.0f) {
        if (error != nullptr) *error = where + "\"damage\" cannot be negative";
        return false;
    }
    if (out.speed <= 0.0f) {
        if (error != nullptr) *error = where + "\"speed\" must be above zero";
        return false;
    }
    if (out.follow_range <= 0.0f) {
        if (error != nullptr) *error = where + "\"follow_range\" must be above zero";
        return false;
    }
    if (out.alert_box < 0.0f) {
        if (error != nullptr) *error = where + "\"alert_box\" cannot be negative";
        return false;
    }
    // A body with no height has no box and is solved as a player's 1.8 while its model is
    // shorter -- the state this field exists to end, so zero is refused rather than defaulted.
    if (out.height <= 0.0f) {
        if (error != nullptr) *error = where + "\"height\" must be above zero";
        return false;
    }
    // A step height of zero is a body that cannot walk up a slab -- a legless one, and a
    // legal thing to write; a negative one is arithmetic that puts it through the floor.
    if (out.step_height < 0.0f) {
        if (error != nullptr) *error = where + "\"step_height\" cannot be negative";
        return false;
    }
    if (out.safe_fall_distance < 0.0f) {
        if (error != nullptr) *error = where + "\"safe_fall_distance\" cannot be negative";
        return false;
    }
    // A negative multiplier would heal a landing, and so would a negative damage.
    if (out.fall_damage_multiplier < 0.0f) {
        if (error != nullptr) *error = where + "\"fall_damage_multiplier\" cannot be negative";
        return false;
    }
    if (out.armor < 0.0f) {
        if (error != nullptr) *error = where + "\"armor\" cannot be negative";
        return false;
    }
    // A share: below zero would amplify a shove, above one would reverse it.
    if (out.knockback_resistance < 0.0f || out.knockback_resistance > 1.0f) {
        if (error != nullptr) *error = where + "\"knockback_resistance\" must be between 0 and 1";
        return false;
    }
    // A share of spawns, like every other chance here: above one is always, below zero never.
    if (out.offhand_chance < 0.0f || out.offhand_chance > 1.0f) {
        if (error != nullptr) *error = where + "\"offhand_chance\" must be between 0 and 1";
        return false;
    }
    // A roll with nothing to give: the chance is the item's, so a body that states one has to
    // state the other. An item with no chance is a mob that never spawns holding it, and is
    // legal -- it still names the item the body treats as its offhand light.
    if (out.offhand_chance > 0.0f && out.offhand_item.empty()) {
        if (error != nullptr) {
            *error = where + "\"offhand_chance\" needs an \"offhand_item\" to roll for";
        }
        return false;
    }
    if (out.anger_min_ticks < 0 || out.anger_max_ticks < out.anger_min_ticks) {
        if (error != nullptr) {
            *error = where + "\"anger_window\" must run forwards and cannot be negative";
        }
        return false;
    }
    return true;
}

} // namespace

MobRegistry& MobRegistry::get_instance() {
    static MobRegistry registry;
    return registry;
}

bool MobRegistry::load_from_json(const std::string& text, std::string* error) {
    std::vector<MobAttributes> parsed;
    if (!parse_mobs_json(text, parsed, error)) return false;
    // Only on success: a file that failed to parse is a mistake to fix, not a reason
    // for every body in the game to lose its numbers.
    mobs_ = std::move(parsed);
    return true;
}

bool parse_mobs_json(const std::string& text, std::vector<MobAttributes>& mobs,
                     std::string* error) {
    JsonValue root;
    std::string parse_error;
    if (!schematic::parse_json(text, root, &parse_error)) {
        if (error != nullptr) *error = "not JSON: " + parse_error;
        return false;
    }
    const JsonValue* entries = root.is_object() ? root.member("mobs") : nullptr;
    if (entries == nullptr || !entries->is_object()) {
        if (error != nullptr) *error = "expected {\"mobs\": {...}}";
        return false;
    }
    std::vector<MobAttributes> parsed;
    parsed.reserve(entries->members().size());
    for (const auto& [name, value] : entries->members()) {
        if (!name.empty() && name[0] == '_') continue;  // a comment, like every data file here
        MobAttributes attributes;
        if (!read_mob(name, value, attributes, error)) return false;
        parsed.push_back(std::move(attributes));
    }
    mobs = std::move(parsed);
    return true;
}

const MobAttributes* MobRegistry::find(const std::string& name) const noexcept {
    for (const MobAttributes& mob : mobs_) {
        if (mob.name == name) return &mob;
    }
    return nullptr;
}

} // namespace VoxelEngine
