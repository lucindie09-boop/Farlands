#ifndef FARLANDS_UI_SETTINGS_CODEC_HPP
#define FARLANDS_UI_SETTINGS_CODEC_HPP

// -----------------------------------------------------------------------------
// A settings row's value as the text `settings.cfg` stores, and the text back.
//
// The game writes its file through `ConfigFile` (`settings_menu_save.cpp`): a
// `[section]` holding `key=value` lines, a boolean as `true`/`false`, a number as
// its shortest decimal, a colour as four 0..1 numbers. V1's own file
// (`v1_settings.cfg`) used `1`/`0` and `section/key` addresses; adopting the
// game's file (decision D6) means the two encodings meet, and this header is the
// one place the difference between them is written down.
//
// Header-only because the test binary links a fixed source list: a new `.cpp`
// here would compile into the extension and not into the test binary.
//
//    cfg::format_value(row, value)   -> "true", "16", "2", "0.060000,..."
//    cfg::parse_value(row, "true", v) -> true, with v clamped to the row
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

#include "ui/settings_schema.hpp"
#include "ui/v1_settings_table.hpp"

namespace farlands {
namespace ui {
namespace cfg {

// The two words the game's file carries for a switch. V1's old file used 1 and 0;
// `parse_value` takes both, so an imported line is read rather than refused.
inline constexpr const char* kTrue = "true";
inline constexpr const char* kFalse = "false";

// One value as `settings.cfg` writes it. An action carries nothing and answers an
// empty string; a caller should not store one.
[[nodiscard]] inline std::string format_value(const Row& row, const Value& value) {
    switch (row.kind) {
        case RowKind::kToggle:
            return value.flag ? kTrue : kFalse;
        case RowKind::kSlider: {
            char buffer[64];
            std::snprintf(buffer, sizeof(buffer), "%.6g", value.number);
            return std::string(buffer);
        }
        case RowKind::kChoice: {
            char buffer[16];
            std::snprintf(buffer, sizeof(buffer), "%d", static_cast<int>(value.choice));
            return std::string(buffer);
        }
        case RowKind::kColour: {
            char buffer[96];
            std::snprintf(buffer, sizeof(buffer), "%.6f,%.6f,%.6f,%.6f",
                          static_cast<double>(value.colour.r),
                          static_cast<double>(value.colour.g),
                          static_cast<double>(value.colour.b),
                          static_cast<double>(value.colour.a));
            return std::string(buffer);
        }
        case RowKind::kAction:
            break;
    }
    return std::string();
}

// The text back as this row's kind of value, clamped. False when the text is not
// that kind -- the caller keeps the default and says why. `table_file::parse_value`
// already reads the older 1/0 flags and the same numbers, so this is that reader
// with the game's spelling first and its result kept.
[[nodiscard]] inline bool parse_value(const Row& row, std::string_view text, Value& out) {
    // A switch's own words come first; the shared reader takes them as well, this
    // only keeps the intent of the file explicit.
    if (row.kind == RowKind::kToggle) {
        if (text == kTrue) {
            out = clamp_to_row(row, Value::of_flag(true));
            return true;
        }
        if (text == kFalse) {
            out = clamp_to_row(row, Value::of_flag(false));
            return true;
        }
    }
    return table_file::parse_value(row, text, out);
}

// `settings.cfg`'s address, split: `Section::cfg_section` and the row's key.
[[nodiscard]] inline std::string_view section_of(std::string_view path) {
    const size_t slash = path.find('/');
    return slash == std::string_view::npos ? path : path.substr(0, slash);
}

[[nodiscard]] inline std::string_view key_of(std::string_view path) {
    const size_t slash = path.find('/');
    return slash == std::string_view::npos ? std::string_view() : path.substr(slash + 1);
}

} // namespace cfg
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_SETTINGS_CODEC_HPP
