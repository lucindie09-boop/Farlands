#ifndef FARLANDS_JSON_CONFIG_HPP
#define FARLANDS_JSON_CONFIG_HPP

// -----------------------------------------------------------------------------
// The field reader every data loader shares.
//
// A loader here no longer parses with the engine. It is handed the file's BYTES
// -- the client reads them through the platform's file interface, because a
// packaged build keeps `data/*.json` inside its pack where a plain file read
// cannot reach them; the tools and the test binary read the same file off disk
// and hand over the same bytes -- and walks `schematic::JsonValue`. This header is the part of that
// walk they all need: is this member here, and give me its number or its text.
//
// Two tolerances are deliberate, because the data files were written against the
// engine's `Variant` conversion and this batch may not change what they mean:
//   * a NUMBER field also accepts a bool (0/1) and a NUMERIC STRING ("16"), which
//     `static_cast<int64_t>(Variant)` accepted;
//   * a member that is present but holds the wrong type reads as zero, not as the
//     field's default, because `Dictionary::get(key, default)` only fell back when
//     the key was ABSENT and the cast then produced 0.
// Text is stricter on purpose: only a JSON string is a name. A number where a name
// belongs reads as absent rather than being stringified into "5".
// -----------------------------------------------------------------------------

#include <cstdint>
#include <cstdlib>
#include <string>

#include "core/json_file.hpp"
#include "schematic/minimal_json.hpp"

namespace VoxelEngine {
namespace json_config {

using schematic::JsonValue;

// The named member, or nullptr when the parent is not an object or the key is
// absent. Every loader here treats absent and null the same way.
[[nodiscard]] inline const JsonValue* member(const JsonValue& parent, const char* key) noexcept {
    if (key == nullptr || !parent.is_object()) {
        return nullptr;
    }
    return parent.member(std::string(key));
}

// A JSON number, a bool (0/1) or a numeric string. False for anything else.
[[nodiscard]] inline bool as_number(const JsonValue* value, double& out) noexcept {
    if (value == nullptr) {
        return false;
    }
    if (value->is_number()) {
        out = value->as_number();
        return true;
    }
    if (value->is_bool()) {
        out = value->as_bool() ? 1.0 : 0.0;
        return true;
    }
    if (value->is_string()) {
        const std::string& text = value->as_string();
        if (text.empty()) {
            return false;
        }
        char* end = nullptr;
        const double parsed = std::strtod(text.c_str(), &end);
        if (end == text.c_str()) {
            return false;
        }
        out = parsed;
        return true;
    }
    return false;
}

// The number as an integer: an int field written as 2.0 is 2, as the Variant cast
// truncated it. Anything outside int64's range is not a number at all, so a data
// file writing 1e30 gets the field's default rather than undefined behaviour.
[[nodiscard]] inline bool as_int(const JsonValue* value, int64_t& out) noexcept {
    double number = 0.0;
    if (!as_number(value, number)) {
        return false;
    }
    // 2^63 is exact as a double and out of int64's range, so the upper bound is
    // exclusive; the lower one is inclusive because -2^63 is a valid int64.
    if (!(number >= -9223372036854775808.0 && number < 9223372036854775808.0)) {
        return false;
    }
    out = static_cast<int64_t>(number);
    return true;
}

// A field the way `Dictionary::get(key, default)` plus a cast read it: the default
// when the key is absent, 0 when it is present but not a number.
[[nodiscard]] inline int64_t variant_int(const JsonValue* value, int64_t fallback) noexcept {
    if (value == nullptr) {
        return fallback;
    }
    int64_t out = 0;
    // A present-but-non-numeric field reads as 0, so the false return is the
    // "present but wrong type" case and is deliberately not reported.
    (void)as_int(value, out);
    return out;
}

[[nodiscard]] inline double variant_double(const JsonValue* value, double fallback) noexcept {
    if (value == nullptr) {
        return fallback;
    }
    double out = 0.0;
    // Same tolerance as variant_int: wrong type reads as 0, not the fallback.
    (void)as_number(value, out);
    return out;
}

// A JSON string, and nothing else. Leaves `out` untouched when the value is absent
// or another type, which is why a caller seeding `out` with a default gets the
// default back.
[[nodiscard]] inline bool as_text(const JsonValue* value, std::string& out) {
    if (value == nullptr || !value->is_string()) {
        return false;
    }
    out = value->as_string();
    return true;
}

// Reads and parses a config file whose root must be an object, off disk. This is
// the tools' and the test binary's path; the CLIENT does not use it -- it reads the
// bytes through the platform's file interface and hands them to the loader's
// `load_from_json(text)`, because a file inside a packaged build's pack has no
// filesystem path.
[[nodiscard]] inline bool read_object_file(const std::string& path, JsonValue& out,
                                           std::string* error = nullptr) {
    std::string text;
    if (!json_detail::read_text_file(path, text)) {
        return false;
    }
    return json_detail::parse_object_text(text, out, error);
}

} // namespace json_config
} // namespace VoxelEngine

#endif // FARLANDS_JSON_CONFIG_HPP
