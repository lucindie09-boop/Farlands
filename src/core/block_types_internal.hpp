#pragma once

// The pieces BOTH JSON readers need: the small accessors that stand in for the
// `Dictionary`/`Variant` reads the two files used to make, and copying a parsed
// BlockShape into a block and deriving its two static box lists from the parts.
// core/block_types_shapes.cpp defines the latter; core/block_types_load.cpp (the
// block definitions) calls it as well, so it cannot stay file-local.
//
// The guard is kept exactly as it was: under fuzzing these translation units still
// compile to nothing. The loaders themselves no longer need it -- they read through
// core/json_file.hpp, which is engine-free -- so the guard can go the day the fuzz
// lists are ready to carry the parse as well.

#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION

#include <cstdint>
#include <string>
#include <string_view>

#include "core/base_types.hpp"
#include "core/block_types.hpp"
#include "schematic/minimal_json.hpp"

namespace VoxelEngine {

// The reads the block and shape readers make of one parsed document, in the terms
// the engine's Dictionary used to answer them: `d.has(key)` was a pointer that may
// be absent, `d[key]` a value of whatever type the file happened to hold, and
// `Variant::booleanize` the flag conversion. Naming them once here is what let both
// readers stop carrying a `godot::` include.
namespace block_json {

using schematic::JsonValue;

// `d.has(key)` / `d[key]` in one call: null when the key is absent, which is the
// case every caller already handled as "leave the field alone".
[[nodiscard]] inline const JsonValue* member(const JsonValue& object, const char* key) {
    return object.is_object() ? object.member(key) : nullptr;
}

// `godot::String(d[key])` for the keys that name things: "" when absent, and also
// "" for a non-string, where the engine's conversion would have spelled a number
// out ("5"). No data file stores a name as a number, and the digest test hashes the
// document rather than this read, so the difference is named in the batch report
// instead of being papered over with a number-to-text formatter.
[[nodiscard]] inline std::string text(const JsonValue& object, const char* key) {
    const JsonValue* value = member(object, key);
    if (value == nullptr || !value->is_string()) return std::string();
    return value->as_string();
}

// Variant::booleanize, which is what every flag in these files went through: false
// for null, the value for a bool, non-zero for a number, and non-empty for a string,
// an array or an object.
[[nodiscard]] inline bool truth(const JsonValue& value) {
    switch (value.type()) {
        case JsonValue::Type::Bool:
            return value.as_bool();
        case JsonValue::Type::Number:
            return value.as_number() != 0.0;
        case JsonValue::Type::String:
            return !value.as_string().empty();
        case JsonValue::Type::Array:
            return !value.items().empty();
        case JsonValue::Type::Object:
            return !value.members().empty();
        case JsonValue::Type::Null:
            break;
    }
    return false;
}

[[nodiscard]] inline bool flag(const JsonValue& object, const char* key, bool fallback) {
    const JsonValue* value = member(object, key);
    return value == nullptr ? fallback : truth(*value);
}

// `static_cast<double>(d[key])` / `static_cast<int64_t>(d[key])`. A key that is
// present but not a number reads as `fallback`, which is the zero the engine's null
// Variant converted to; a key that is absent is only read at all after `member()`
// has said so, so the caller's "has this field" test is preserved exactly.
[[nodiscard]] inline double number(const JsonValue& object, const char* key, double fallback = 0.0) {
    const JsonValue* value = member(object, key);
    return (value != nullptr && value->is_number()) ? value->as_number() : fallback;
}

[[nodiscard]] inline int64_t integer(const JsonValue& object, const char* key,
                                     int64_t fallback = 0) {
    const JsonValue* value = member(object, key);
    return (value != nullptr && value->is_number()) ? static_cast<int64_t>(value->as_number())
                                                    : fallback;
}

// The array a key holds, or null: an absent key and a non-array are the same
// "nothing to read" that the empty Variant used to be.
[[nodiscard]] inline const JsonValue* array(const JsonValue& object, const char* key) {
    const JsonValue* value = member(object, key);
    return (value != nullptr && value->is_array()) ? value : nullptr;
}

// The two diagnostics these files raise, through the core's log seam: the host
// decides where a line goes (inside the game the bindings install a Godot sink), so
// the loaders keep saying what happened without knowing the engine exists.
inline void log_error(const std::string& line) {
    farlands::active_log_sink()->write(farlands::LogLevel::kError, farlands::StringView(line));
}

inline void log_warning(const std::string& line) {
    farlands::active_log_sink()->write(farlands::LogLevel::kWarning, farlands::StringView(line));
}

} // namespace block_json

void apply_shape_to_block(const BlockShape& shape, BlockType& bt, std::string_view block_name,
                          std::string_view shape_name);

} // namespace VoxelEngine

#endif  // FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
