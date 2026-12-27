#ifndef FARLANDS_UI_SETTINGS_CFG_HPP
#define FARLANDS_UI_SETTINGS_CFG_HPP

// -----------------------------------------------------------------------------
// The game's `settings.cfg`, written and read by the client.
//
// The format is the game's config format: a `[section]` line, then `key=value` lines, and
// the section a row lives in is the one its address already names (two Sky rows
// are under `[render]`, the rest under `[lighting]`). The value text is
// `settings_codec.hpp`'s; this header owns the sections, the order and the
// one-time import.
//
// Adoption is the point: `settings.cfg` is the file the client reads, so a
// player who ran the game and then the client finds their rows where they left them.
// The old `v1_settings.cfg` is read once -- when `settings.cfg` does not exist
// yet -- and its rows are written into the new file, so an upgrade loses nothing.
//
// Rules kept from V1's old file:
//   * a missing file is the table's defaults, with no message;
//   * an unknown section or key and a value the row cannot hold each add one
//     message and leave the default;
//   * the write is atomic, through `Platform::atomic_write_text`.
//
// Header-only for the same reason as the codec: the test binary's source list is
// fixed, and a `.cpp` here would not reach the test binary.
// -----------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/platform.hpp"
#include "ui/settings_codec.hpp"
#include "ui/v1_settings_table.hpp"

namespace farlands {
namespace ui {
namespace cfg_file {

// The game's path: the file the settings menu writes.
inline constexpr const char* kSettingsCfgPath = "user://settings.cfg";
// The file V1 wrote before D6. Read once, then left alone.
inline constexpr const char* kLegacyPath = "user://v1_settings.cfg";

// The file's text: one section after another in table order, each row once, and
// only the rows the store actually carries (a default is not a value someone chose).
[[nodiscard]] inline std::string format_file(const table_file::Store& store) {
    std::string text;
    text += "# Farlands settings. One [section] and key=value a line.\n";
    std::string section;
    table_file::for_each_row([&store, &text, &section](const Row&, const std::string& path) {
        const table_file::Entry* entry = store.find(path);
        if (entry == nullptr || !entry->stored) return;
        const std::string_view part = cfg::section_of(path);
        if (std::string(part) != section) {
            section.assign(part);
            text += '\n';
            text += '[';
            text += section;
            text += "]\n";
        }
        text += std::string(cfg::key_of(path));
        text += '=';
        text += entry->text;
        text += '\n';
    });
    return text;
}

// What a load found: the rows the file set and one message per line it could not use.
struct Load {
    table_file::Store store;
    int32_t set_rows = 0;
    std::vector<std::string> messages;
};

// Parses a `settings.cfg`. A key is a row's key inside its current section; a line
// before any section is a message, not a guess.
[[nodiscard]] inline Load parse_file(std::string_view text, const table_file::Store& defaults) {
    Load out;
    out.store = defaults;
    std::string section;
    size_t line_number = 0;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        const std::string_view raw = end == std::string_view::npos ? text.substr(start)
                                                                   : text.substr(start, end - start);
        ++line_number;
        std::string_view line = table_file::detail::trim(raw);
        const std::string where = std::string("settings.cfg:") + std::to_string(line_number);
        if (!line.empty() && line.front() != '#') {
            if (line.front() == '[' && line.back() == ']') {
                line.remove_prefix(1);
                line.remove_suffix(1);
                section.assign(table_file::detail::trim(line));
            } else {
                const size_t equals = line.find('=');
                if (equals == std::string_view::npos) {
                    std::string message = where;
                    message += ": no '=' in '";
                    message.append(line);
                    message += "', line dropped";
                    out.messages.push_back(message);
                } else {
                    const std::string key(table_file::detail::trim(line.substr(0, equals)));
                    const std::string_view value = table_file::detail::trim(line.substr(equals + 1));
                    std::string path = section;
                    path += '/';
                    path += key;
                    bool known = false;
                    bool applied = false;
                    table_file::for_each_row([&](const Row& row, const std::string& row_path) {
                        if (known || row_path != path) return;
                        known = true;
                        Value parsed;
                        if (cfg::parse_value(row, value, parsed)) {
                            out.store.set(path, cfg::format_value(row, parsed));
                            applied = true;
                        }
                    });
                    if (!known) {
                        std::string message = where;
                        message += ": unknown key '";
                        message += path;
                        message += "', ignored";
                        out.messages.push_back(message);
                    } else if (!applied) {
                        std::string message = where;
                        message += ": '";
                        message += path;
                        message += '=';
                        message.append(value);
                        message += "' is not a value, default kept";
                        out.messages.push_back(message);
                    } else {
                        ++out.set_rows;
                    }
                }
            }
        }
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return out;
}

// What a load-or-import did, so a headless run can print it.
struct Open {
    Load load;
    bool imported = false;
};

// Reads `settings.cfg`. When it is absent and the old file exists, the old file's
// rows are imported (`v1_settings.cfg`'s `section/key=value` lines are the same
// addresses), written into the new file, and reported as imported.
[[nodiscard]] inline Open open(farlands::Platform& platform, const table_file::Store& defaults,
                               std::string* error = nullptr) {
    Open out;
    std::string text;
    if (platform.read_text(kSettingsCfgPath, text)) {
        out.load = cfg_file::parse_file(text, defaults);
        return out;
    }
    std::string legacy;
    if (!platform.read_text(kLegacyPath, legacy)) {
        out.load.store = defaults;
        return out;
    }
    const table_file::Load old = table_file::parse_file(legacy, defaults);
    out.load.store = old.store;
    out.load.set_rows = old.set_rows;
    out.load.messages = old.messages;
    out.imported = true;
    if (!platform.atomic_write_text(kSettingsCfgPath, cfg_file::format_file(out.load.store))) {
        if (error != nullptr) *error = "could not write " + std::string(kSettingsCfgPath);
    }
    return out;
}

// Writes the file atomically: temp then rename.
[[nodiscard]] inline bool save(farlands::Platform& platform, const table_file::Store& store,
                               std::string* error = nullptr) {
    if (!platform.atomic_write_text(kSettingsCfgPath, cfg_file::format_file(store))) {
        if (error != nullptr) *error = "could not write " + std::string(kSettingsCfgPath);
        return false;
    }
    return true;
}

} // namespace cfg_file
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_SETTINGS_CFG_HPP
