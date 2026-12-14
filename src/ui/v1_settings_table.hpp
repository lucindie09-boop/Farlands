#ifndef FARLANDS_UI_V1_SETTINGS_TABLE_HPP
#define FARLANDS_UI_V1_SETTINGS_TABLE_HPP

// -----------------------------------------------------------------------------
// Every row of the game's settings table, as text in V1's own settings file.
//
// The table (`ui/settings_table.hpp` through `ui/settings_categories.hpp`) is the game's: 66
// rows over six headings, each with the `section/key` address `settings.cfg` stores it under,
// plus the makers' three `[gui]` rows (`kMakerRows`), which the game saves with the table and no
// page holds. The walk is the categories' and not the table's pages, because the page has SEVEN
// areas -- Advanced Rendering is the categories' and not a `table::Page` -- and a walk that
// missed it left its fifteen rows drawn by the screen and stored by nobody. V1 keeps its own file
// (`v1_settings.cfg`) and never writes `settings.cfg`, so a row a person moves in V1 has
// to live here or it is lost on the next launch.
//
// This header is the codec and nothing else: a row's value as the text the file carries,
// the text back as a value (clamped to the row, the way the menu clamps it), and the
// whole store as a file with the same rules the four V1 rows already follow --
//
//     render/distance=16
//     gui/scale=2
//     lighting/day_zenith_color=0.060000,0.200000,0.850000,1.000000
//
//   * a missing file is the table's defaults, with no message;
//   * an unknown key, a malformed line and a value out of range each fall back to the
//     default and add one message;
//   * a half-written line is dropped and the rest kept;
//   * the write is atomic, through `Platform::atomic_write_text`.
//
// Engine-free: `Platform`, `std::string` and the table's own structs. The test binary
// reads a table straight out of a string, and `--settings-demo` writes one to a temp file
// and reads it back.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/platform.hpp"
#include "ui/settings_categories.hpp"
#include "ui/settings_schema.hpp"
#include "ui/settings_table.hpp"

namespace farlands {
namespace ui {
namespace table_file {

// One stored row: its `section/key` address and the text of its value.
struct Entry {
    std::string path;
    std::string text;
    // False for a row that is only here because `default_store` filled it in. A run applies
    // the stored rows, not the defaults: applying a default over the flag the run was started
    // with (`--chunks 6`) would undo the flag on the first frame.
    bool stored = false;
};

// Every stored row. Rows the file does not carry are absent here and read as the table's
// default, which is what makes an older file usable with a newer table.
struct Store {
    std::vector<Entry> entries;

    [[nodiscard]] const Entry* find(std::string_view path) const {
        for (const Entry& entry : entries) {
            if (entry.path == path) return &entry;
        }
        return nullptr;
    }
    void set(std::string path, std::string text) {
        for (Entry& entry : entries) {
            if (entry.path == path) {
                entry.text = std::move(text);
                entry.stored = true;
                return;
            }
        }
        entries.push_back(Entry{std::move(path), std::move(text), true});
    }
};

// The makers' own rows: three keys of the game's `[gui]` section that belong to the Skin Maker
// and the block maker rather than to a page of the table, so no page walk can reach them. The
// game writes them with the rest of the table (`settings_menu_save.cpp:86-88`, `set_value("gui",
// ...)`) and reads them back when a maker opens, so a file V1 writes has to carry them or the
// maker's dark mode and noise die with the run. The ranges are the game's sliders' own.
inline constexpr Row kMakerRows[] = {
    {"skin_dark_mode", "Dark mode", RowKind::kToggle, 0.0, 1.0, 1.0, 0, 0, 0.0, false, Color{1, 1, 1, 1}},
    {"skin_noise", "Noise", RowKind::kSlider, 0.0, 100.0, 1.0, 0, 0, 0.0, false, Color{1, 1, 1, 1}},
    {"block_noise", "Noise", RowKind::kSlider, 0.0, 100.0, 1.0, 0, 0, 0.0, false, Color{1, 1, 1, 1}},
};
inline constexpr size_t kMakerRowCount = sizeof(kMakerRows) / sizeof(kMakerRows[0]);
// The section the game stores them under.
inline constexpr const char* kMakerSection = "gui";

// Every row of every heading, in the page's order, through `fn(row, "section/key")`. The address
// comes from the SECTION the row is listed in, which is where `settings.cfg` stores it:
// two rows of the Sky area are under `[render]` and the rest under `[lighting]`. The walk is
// `categories::kCategories` and not `table::kPages`, because Advanced Rendering is a category
// made of three sections and not a page of the table. The makers' three rows come last, under
// `[gui]`.
template <typename Fn>
void for_each_row(Fn&& fn) {
    for (size_t c = 0; c < categories::kCategoryCount; ++c) {
        const categories::Category& category = categories::kCategories[c];
        for (size_t part = 0; part < category.part_count; ++part) {
            const Section& section = *category.parts[part];
            for (size_t index = 0; index < section.row_count; ++index) {
                const Row& row = section.rows[index];
                if (row.kind == RowKind::kAction) continue;
                fn(row, cfg_path(section.cfg_section, row.key));
            }
        }
    }
    for (size_t index = 0; index < kMakerRowCount; ++index) {
        fn(kMakerRows[index], cfg_path(kMakerSection, kMakerRows[index].key));
    }
}

// The number of rows a person can set a value on (an action button carries none).
[[nodiscard]] inline size_t settable_row_count() {
    size_t total = 0;
    for_each_row([&total](const Row&, const std::string&) { ++total; });
    return total;
}

// One value as the file's text. A slider keeps six significant digits and drops the ones a
// double carries past its grid; a colour is four 0..1 numbers with a comma between them.
[[nodiscard]] inline std::string format_value(const Row& row, const Value& value) {
    char buffer[128];
    switch (row.kind) {
        case RowKind::kToggle:
            return value.flag ? "1" : "0";
        case RowKind::kSlider:
            std::snprintf(buffer, sizeof(buffer), "%.6g", value.number);
            return std::string(buffer);
        case RowKind::kChoice:
            std::snprintf(buffer, sizeof(buffer), "%d", static_cast<int>(value.choice));
            return std::string(buffer);
        case RowKind::kColour:
            std::snprintf(buffer, sizeof(buffer), "%.6f,%.6f,%.6f,%.6f",
                          static_cast<double>(value.colour.r),
                          static_cast<double>(value.colour.g),
                          static_cast<double>(value.colour.b),
                          static_cast<double>(value.colour.a));
            return std::string(buffer);
        case RowKind::kAction:
            break;
    }
    return std::string();
}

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

// A whole token of digits, a sign, a decimal point or an exponent. `strtod` alone would
// take "1.5junk" and "inf", which are not values this file means.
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

[[nodiscard]] inline bool parse_flag(std::string_view text, bool& out) {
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

} // namespace detail

// The text back as a value, clamped to the row. False when the text is not that row's kind
// of value; the caller keeps the default and says why.
[[nodiscard]] inline bool parse_value(const Row& row, std::string_view text, Value& out) {
    const std::string_view trimmed = detail::trim(text);
    switch (row.kind) {
        case RowKind::kToggle: {
            bool flag = false;
            if (!detail::parse_flag(trimmed, flag)) return false;
            out = clamp_to_row(row, Value::of_flag(flag));
            return true;
        }
        case RowKind::kSlider: {
            double number = 0.0;
            if (!detail::parse_number(trimmed, number)) return false;
            out = clamp_to_row(row, Value::of_number(number));
            return true;
        }
        case RowKind::kChoice: {
            double number = 0.0;
            if (!detail::parse_number(trimmed, number)) return false;
            out = clamp_to_row(row, Value::of_choice(static_cast<int32_t>(std::llround(number))));
            return true;
        }
        case RowKind::kColour: {
            farlands::Color colour{};
            float parts[4] = {1.0f, 1.0f, 1.0f, 1.0f};
            int32_t found = 0;
            size_t start = 0;
            while (start <= trimmed.size() && found < 4) {
                const size_t comma = trimmed.find(',', start);
                const std::string_view piece =
                    comma == std::string_view::npos ? trimmed.substr(start)
                                                    : trimmed.substr(start, comma - start);
                double number = 0.0;
                if (!detail::parse_number(detail::trim(piece), number)) return false;
                parts[found++] = static_cast<float>(number);
                if (comma == std::string_view::npos) break;
                start = comma + 1;
            }
            if (found != 4) return false;
            colour = farlands::Color{parts[0], parts[1], parts[2], parts[3]};
            out = clamp_to_row(row, Value::of_colour(colour));
            return true;
        }
        case RowKind::kAction:
            break;
    }
    return false;
}

// The whole table at its defaults, so a first run and a file that names nothing are the
// same store.
[[nodiscard]] inline Store default_store() {
    Store store;
    for_each_row([&store](const Row& row, const std::string& path) {
        // Pushed rather than `set`: a default is not a value the file carried, so a run does
        // not apply it over the flag it was started with.
        store.entries.push_back(Entry{path, format_value(row, default_value(row)), false});
    });
    return store;
}

// What a load found: the rows the file set and one message per line it could not use.
struct Load {
    Store store;
    int32_t set_rows = 0;
    std::vector<std::string> messages;
};

// Parses a whole file. A line without '=' is dropped; a key that is not a row of the table
// is dropped with one message; a line that is a row with a value it cannot hold keeps the
// default and says so. Comments (`#`) and blank lines are not errors.
[[nodiscard]] inline Load parse_file(std::string_view text, const Store& defaults) {
    Load out;
    out.store = defaults;
    size_t line_number = 0;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        const std::string_view raw = end == std::string_view::npos
                                         ? text.substr(start)
                                         : text.substr(start, end - start);
        ++line_number;
        const std::string_view line = detail::trim(raw);
        const std::string where = "v1_settings.cfg:" + std::to_string(line_number);
        // A `[header]` line opens a block the flat rows do not own: the shaders' own section is
        // one (`shaders_page::kCfgSection`), and its keys carry no '/', so they are skipped with
        // the other rows this parser leaves to their own reader.
        if (!line.empty() && line.front() != '#' && line.front() != '[') {
            const size_t equals = line.find('=');
            if (equals == std::string_view::npos) {
                out.messages.push_back(where + ": no '=' in '" + std::string(line) +
                                       "', line dropped");
            } else {
                const std::string_view key = detail::trim(line.substr(0, equals));
                const std::string_view value = detail::trim(line.substr(equals + 1));
                // A key without a section is one of V1's own four rows, which
                // `v1_settings_file.hpp` reads; this parser leaves it alone.
                if (key.find('/') != std::string_view::npos) {
                    bool known = false;
                    bool applied = false;
                    for_each_row([&](const Row& row, const std::string& path) {
                        if (known || path != key) return;
                        known = true;
                        Value parsed;
                        if (parse_value(row, value, parsed)) {
                            out.store.set(path, format_value(row, parsed));
                            applied = true;
                        }
                    });
                    if (!known) {
                        out.messages.push_back(where + ": unknown key '" + std::string(key) +
                                               "', ignored");
                    } else if (!applied) {
                        out.messages.push_back(where + ": '" + std::string(key) + "=" +
                                               std::string(value) + "' is not a value, default kept");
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

// The file's text for a store: one row a line, in table order, with a header that says what
// the file is. The order is the table's own, so two writes of one store are one text.
// The rows the store carries and nothing else, in table order: a value someone chose, not a
// default. A file of defaults would make the second run apply them over the flags the run was
// started with (`--chunks 6`), which is the one thing a settings file must not do. This is
// also what a live run appends under V1's own four keys, so the file has one writer's order.
[[nodiscard]] inline std::string format_body(const Store& store) {
    std::string text;
    for_each_row([&store, &text](const Row& row, const std::string& path) {
        const Entry* entry = store.find(path);
        if (entry == nullptr || !entry->stored) return;
        text += path;
        text += '=';
        text += entry->text;
        text += '\n';
    });
    return text;
}

[[nodiscard]] inline std::string format_file(const Store& store) {
    std::string text;
    text += "# Farlands V1 settings, game rows. One section/key=value a line.\n";
    text += "# This is not the game's settings.cfg -- V1 never writes that file.\n";
    text += format_body(store);
    return text;
}

// Reads the file through the platform. A missing file is the defaults and no message.
[[nodiscard]] inline Load load_file(farlands::Platform& platform, std::string_view path,
                                    const Store& defaults) {
    std::string text;
    if (!platform.read_text(path, text)) {
        Load out;
        out.store = defaults;
        return out;
    }
    return parse_file(text, defaults);
}

// Writes atomically: temp then rename, so a kill mid-write leaves the old file intact.
[[nodiscard]] inline bool save_file(farlands::Platform& platform, std::string_view path,
                                    const Store& store, std::string* error) {
    if (!platform.atomic_write_text(path, format_file(store))) {
        if (error != nullptr) *error = "could not write " + std::string(path);
        return false;
    }
    return true;
}

} // namespace table_file
} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_V1_SETTINGS_TABLE_HPP
