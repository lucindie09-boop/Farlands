#ifndef FARLANDS_UI_V1_SETTINGS_FILE_HPP
#define FARLANDS_UI_V1_SETTINGS_FILE_HPP

// -----------------------------------------------------------------------------
// V1's own settings: `user://settings.cfg`, the game's own file, in a format a line of
// text explains to a person.
//
// The name is the game's on purpose (adopted at cut-over, D6): a player's rows are one file
// whichever build they launched, and the two builds share one compatibility surface. The
// rows below are V1's, and the game's page rows are written beside them as
// `section/key=value`. The old name, `user://v1_settings.cfg`, is read once when the new
// file is not there yet and never written again. The rows V1 owns:
//
//     look_sensitivity=0.0030
//     frustum_culling=1
//     noisy_blocks=25
//     hiz_occlusion=0
//
// Rules, all of them tested:
//   * a missing file is the defaults, with no message (a first run is not an error);
//   * an unknown key, a malformed line and a value out of range each fall back to the
//     default and add ONE message, so a file a future build wrote does not fail the
//     launch but is not silent either;
//   * a half-written file (the power went out mid-write, or the temp file was copied
//     over by hand) keeps every line that parses and drops the rest;
//   * the write is atomic -- temp then rename, through `Platform::atomic_write_text` --
//     so a kill mid-write leaves the previous file intact.
//
// Engine-free: `farlands::Platform`, `std::string` and `core/look.hpp` only. The path is
// a parameter rather than a constant read from here, so a test can point it at a temp
// file and the driver points it at `user://v1_settings.cfg`.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/look.hpp"
#include "core/platform.hpp"

namespace farlands {
namespace ui {
namespace launcher {

// Where V1 keeps its settings: the game's own `settings.cfg`, adopted at cut-over (D6), so the
// two builds share one compatibility surface. The old name is read once, when the new file is
// not there yet, and never written again.
inline constexpr const char* kV1SettingsPath = "user://settings.cfg";
inline constexpr const char* kV1LegacySettingsPath = "user://v1_settings.cfg";

// V1's own rows and their defaults. Deliberately a plain struct with named fields: a
// typo in a key is a compile error at the call site instead of a silently ignored string.
struct V1Settings {
    // The mouse's rate of turn, `core/look.hpp`'s own default and bounds.
    float look_sensitivity = farlands::look::kDefaultSensitivity;
    // The device's frustum test (`VulkanRenderDevice::set_culling_enabled`).
    bool frustum_culling = true;
    // The Shaders menu's Noisy Blocks grain, 0..100; 0 is the effect off, which the
    // environment derives itself.
    float noisy_blocks = 25.0f;
    // The Vulkan Hi-Z occlusion pass (`VulkanRenderDevice::set_hiz_occlusion`). Off by
    // default: at every reachable render distance the pyramid costs more than the
    // overdraw it saves; `--hiz`/`--nohiz` are the run's own A/B and are not saved.
    bool hiz_occlusion = false;
};

// What a load found. `known` counts the lines that set a value; the messages are the
// lines that did not, one each, in file order.
struct SettingsLoad {
    V1Settings values{};
    int32_t known = 0;
    std::vector<std::string> messages;
};

namespace detail {

[[nodiscard]] inline std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) {
        text.remove_suffix(1);
    }
    return text;
}

// "1"/"0", "true"/"false", "on"/"off". Anything else is not a boolean.
[[nodiscard]] inline bool parse_bool(std::string_view text, bool& out) {
    if (text == "1" || text == "true" || text == "on") {
        out = true;
        return true;
    }
    if (text == "0" || text == "false" || text == "off") {
        out = false;
        return true;
    }
    return false;
}

// A whole line of digits, a sign and a decimal point. `std::strtod` alone would accept
// "1.5junk" and "inf", which are not values this file means.
[[nodiscard]] inline bool parse_number(std::string_view text, double& out) {
    if (text.empty()) return false;
    for (const char c : text) {
        const bool ok = (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' ||
                        c == 'E';
        if (!ok) return false;
    }
    const std::string copy(text);
    char* end = nullptr;
    const double value = std::strtod(copy.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(value)) return false;
    out = value;
    return true;
}

[[nodiscard]] inline std::string format_number(double value, int decimals) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
    return std::string(buffer);
}

} // namespace detail

// The file's text for these settings: one key a line, a comment at the top, and the
// same order every time so a diff of two files is readable.
[[nodiscard]] inline std::string format_v1_settings(const V1Settings& settings) {
    std::string text;
    text += "# Farlands V1 settings. One key=value a line; unknown keys are ignored.\n";
    text += "# This is the game's settings.cfg, adopted at cut-over (D6): the two builds share it.\n";
    text += "look_sensitivity=";
    text += detail::format_number(static_cast<double>(settings.look_sensitivity), 4);
    text += "\n";
    text += "frustum_culling=";
    text += settings.frustum_culling ? "1" : "0";
    text += "\n";
    text += "noisy_blocks=";
    text += detail::format_number(static_cast<double>(settings.noisy_blocks), 0);
    text += "\n";
    text += "hiz_occlusion=";
    text += settings.hiz_occlusion ? "1" : "0";
    text += "\n";
    return text;
}

// Parses a whole file. Everything that does not parse is left at `defaults` and
// reported once, in file order; a half-written last line is just another such line.
[[nodiscard]] inline SettingsLoad parse_v1_settings(std::string_view text,
                                                    const V1Settings& defaults) {
    SettingsLoad out;
    out.values = defaults;
    size_t line_number = 0;
    size_t start = 0;
    // A block header (`[shaders]`) opens a section this parser does not read: its lines belong to
    // that block, so a key with no '/' under one is not an unknown row of V1's own.
    bool in_section = false;
    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        const std::string_view raw = end == std::string_view::npos
                                         ? text.substr(start)
                                         : text.substr(start, end - start);
        ++line_number;
        const std::string_view line = detail::trim(raw);
        const std::string where = "v1_settings.cfg:" + std::to_string(line_number);
        if (!line.empty() && line.front() == '[') {
            // A header is not a malformed row.
            in_section = true;
        } else if (!line.empty() && line.front() != '#') {
            const size_t equals = line.find('=');
            if (equals == std::string_view::npos) {
                out.messages.push_back(where + ": no '=' in '" + std::string(line) +
                                       "', line dropped");
            } else {
                const std::string_view key = detail::trim(line.substr(0, equals));
                const std::string_view value = detail::trim(line.substr(equals + 1));
                bool handled = false;
                // A line of the game's own table (`section/key`) is read by
                // `table_file::parse_file`, not here: it is neither known nor a mistake.
                bool key_is_table_row = false;
                if (key == "look_sensitivity") {
                    double number = 0.0;
                    if (detail::parse_number(value, number)) {
                        out.values.look_sensitivity = static_cast<float>(std::clamp(
                            number, static_cast<double>(farlands::look::kMinSensitivity),
                            static_cast<double>(farlands::look::kMaxSensitivity)));
                        handled = true;
                    }
                } else if (key == "frustum_culling") {
                    handled = detail::parse_bool(value, out.values.frustum_culling);
                } else if (key == "noisy_blocks") {
                    double number = 0.0;
                    if (detail::parse_number(value, number)) {
                        out.values.noisy_blocks =
                            static_cast<float>(std::clamp(number, 0.0, 100.0));
                        handled = true;
                    }
                } else if (key == "hiz_occlusion") {
                    handled = detail::parse_bool(value, out.values.hiz_occlusion);
                } else if (key.find('/') != std::string_view::npos) {
                    // A row of the game's own settings table (`section/key`), which
                    // `table_file::parse_file` reads from the same file. Not this parser's,
                    // and not a mistake either: no message.
                    handled = false;
                    key_is_table_row = true;
                } else if (!in_section) {
                    out.messages.push_back(where + ": unknown key '" + std::string(key) +
                                           "', ignored");
                }
                if (handled) {
                    ++out.known;
                } else if (!key_is_table_row &&
                           (key == "look_sensitivity" || key == "frustum_culling" ||
                            key == "noisy_blocks" || key == "hiz_occlusion")) {
                    // A known key with a value the parser does not accept: the default
                    // stands, and the line says why.
                    out.messages.push_back(where + ": '" + std::string(key) + "=" +
                                           std::string(value) + "' is not a value, default kept");
                }
            }
        }
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return out;
}

// Reads the file through the platform. A missing file is the defaults and no message.
[[nodiscard]] inline SettingsLoad load_v1_settings(farlands::Platform& platform,
                                                    std::string_view path,
                                                    const V1Settings& defaults) {
    std::string text;
    if (!platform.read_text(path, text)) {
        // The one-time import: a run that has only the old file reads it, and the next save
        // writes the new name. A missing file is still the defaults and no message.
        if (path == std::string_view(kV1SettingsPath) &&
            platform.read_text(kV1LegacySettingsPath, text)) {
            return parse_v1_settings(text, defaults);
        }
        SettingsLoad out;
        out.values = defaults;
        return out;
    }
    return parse_v1_settings(text, defaults);
}

// Writes the file atomically: temp then rename, so a kill mid-write leaves the previous
// file in place and a reader never sees half a line.
[[nodiscard]] inline bool save_v1_settings(farlands::Platform& platform, std::string_view path,
                                           const V1Settings& settings, std::string* error) {
    if (!platform.atomic_write_text(path, format_v1_settings(settings))) {
        if (error != nullptr) {
            *error = "could not write " + std::string(path);
        }
        return false;
    }
    return true;
}

} // namespace launcher
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_V1_SETTINGS_FILE_HPP
