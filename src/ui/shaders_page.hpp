#ifndef FARLANDS_UI_SHADERS_PAGE_HPP
#define FARLANDS_UI_SHADERS_PAGE_HPP

// -----------------------------------------------------------------------------
// The Shaders page as data: `data/shaders.json` read into the rows a settings page draws.
//
// The game's half is `SettingsMenu::build_shaders_page` and `build_shader_param_rows`
// (`src/godot_bindings/settings_menu_pages_settings.cpp`): the page is grouped by the KIND of
// effect, one category a kind, in the registry's own order and under the registry's own name, and
// a kind with nothing in it is not shown at all. A shader is one row with its on/off switch; its
// parameters are the rows of the shader's own page, which the switch's row opens.
//
// V1 has no sub-page stack, so the parameters sit under the shader's own switch in the same
// section. That is the one difference, and it is a layout difference: the rows, their keys, their
// ranges, their steps and their defaults are the file's, unchanged.
//
// The keys are the file's own, which is what makes the page a settings page rather than a list:
//   * a shader's switch is `enable_key` when the file names one (`world_bend_on`) and
//     `shader_<id>_on` otherwise -- the game's own two spellings;
//   * a parameter's row is the parameter's `key` (`anime_flatten`), which is the uniform's name.
// The section a row is stored under is `[shaders]`, the game's own.
//
// What V1 does not have: the import/export codec rows the game puts on this page, and the pulse
// that dims a shader's own page while the shader is off. Both are the adapter's business, and
// neither is a row of the file.
// -----------------------------------------------------------------------------

#include "schematic/minimal_json.hpp"
#include "ui/settings_schema.hpp"
#include "ui/settings_table.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace farlands::ui::shaders_page {

// The section every row of this page is stored under, the game's own.
inline constexpr std::string_view kCfgSection = "shaders";

// One uniform of one shader, as the file declares it.
struct Param {
    std::string key;
    std::string label;
    // `type` is "bool" or "float" in the file; a bool is a toggle and everything else a slider.
    bool is_bool = false;
    double min_value = 0.0;
    double max_value = 1.0;
    double step = 0.01;
    double default_number = 0.0;
    bool default_flag = false;
    // The unit the game prints after the number (" px", " blocks"), kept for the adapter.
    std::string suffix;
};

// One shader of the registry.
struct Entry {
    std::string id;
    std::string name;
    std::string kind;
    std::string enable_key;
    bool enabled = false;
    std::vector<Param> params;

    // The key the switch's row is stored under: the file's `enable_key`, or `shader_<id>_on`.
    [[nodiscard]] std::string switch_key() const {
        return enable_key.empty() ? "shader_" + id + "_on" : enable_key;
    }
};

// One kind of effect, in the registry's order.
struct Kind {
    std::string id;
    std::string name;
};

struct Document {
    std::vector<Kind> kinds;
    std::vector<Entry> entries;
};

namespace detail {

[[nodiscard]] inline std::string string_of(const VoxelEngine::schematic::JsonValue& value,
                                           std::string_view fallback) {
    return value.is_string() ? value.as_string() : std::string(fallback);
}

[[nodiscard]] inline double number_of(const VoxelEngine::schematic::JsonValue& value, double fallback) {
    return value.is_number() ? value.as_number() : fallback;
}

[[nodiscard]] inline bool bool_of(const VoxelEngine::schematic::JsonValue& value, bool fallback) {
    return value.is_bool() ? value.as_bool() : fallback;
}

}  // namespace detail

// Reads the file's bytes. False with `error` set when the text is not the shape the loader
// expects; every entry that did read is kept, which is the game's own tolerance (a bad parameter
// is a row the page does not draw, not a page that fails to open).
[[nodiscard]] inline bool parse(std::string_view text, Document& out, std::string* error = nullptr) {
    out = Document{};
    VoxelEngine::schematic::JsonValue root;
    std::string parse_error;
    if (!VoxelEngine::schematic::parse_json(text.data(), text.size(), root, &parse_error) || !root.is_object()) {
        if (error != nullptr) {
            *error = parse_error.empty() ? "the shaders file is not an object" : parse_error;
        }
        return false;
    }
    if (const VoxelEngine::schematic::JsonValue* kinds = root.member("kinds"); kinds != nullptr &&
                                                               kinds->is_array()) {
        for (const VoxelEngine::schematic::JsonValue& kind : kinds->items()) {
            if (!kind.is_object()) continue;
            const VoxelEngine::schematic::JsonValue* id = kind.member("kind");
            if (id == nullptr || !id->is_string() || id->as_string().empty()) continue;
            Kind entry;
            entry.id = id->as_string();
            const VoxelEngine::schematic::JsonValue* name = kind.member("name");
            entry.name = name != nullptr ? detail::string_of(*name, entry.id) : entry.id;
            out.kinds.push_back(std::move(entry));
        }
    }
    const VoxelEngine::schematic::JsonValue* shaders = root.member("shaders");
    if (shaders == nullptr || !shaders->is_array()) {
        if (error != nullptr) *error = "the shaders file has no 'shaders' array";
        return false;
    }
    for (const VoxelEngine::schematic::JsonValue& shader : shaders->items()) {
        if (!shader.is_object()) continue;
        const VoxelEngine::schematic::JsonValue* id = shader.member("id");
        if (id == nullptr || !id->is_string() || id->as_string().empty()) continue;
        Entry entry;
        entry.id = id->as_string();
        const VoxelEngine::schematic::JsonValue* name = shader.member("name");
        entry.name = name != nullptr ? detail::string_of(*name, entry.id) : entry.id;
        const VoxelEngine::schematic::JsonValue* kind = shader.member("kind");
        entry.kind = kind != nullptr ? detail::string_of(*kind, "screen") : "screen";
        const VoxelEngine::schematic::JsonValue* enable = shader.member("enable_key");
        if (enable != nullptr) entry.enable_key = detail::string_of(*enable, "");
        const VoxelEngine::schematic::JsonValue* enabled = shader.member("enabled");
        if (enabled != nullptr) entry.enabled = detail::bool_of(*enabled, false);
        if (const VoxelEngine::schematic::JsonValue* params = shader.member("params"); params != nullptr &&
                                                                        params->is_array()) {
            for (const VoxelEngine::schematic::JsonValue& param : params->items()) {
                if (!param.is_object()) continue;
                const VoxelEngine::schematic::JsonValue* key = param.member("key");
                if (key == nullptr || !key->is_string() || key->as_string().empty()) continue;
                Param row;
                row.key = key->as_string();
                const VoxelEngine::schematic::JsonValue* label = param.member("label");
                row.label = label != nullptr ? detail::string_of(*label, row.key) : row.key;
                const VoxelEngine::schematic::JsonValue* type = param.member("type");
                row.is_bool = type != nullptr && detail::string_of(*type, "float") == "bool";
                if (const VoxelEngine::schematic::JsonValue* value = param.member("min"); value != nullptr) {
                    row.min_value = detail::number_of(*value, row.min_value);
                }
                if (const VoxelEngine::schematic::JsonValue* value = param.member("max"); value != nullptr) {
                    row.max_value = detail::number_of(*value, row.max_value);
                }
                if (const VoxelEngine::schematic::JsonValue* value = param.member("step"); value != nullptr) {
                    row.step = detail::number_of(*value, row.step);
                }
                if (const VoxelEngine::schematic::JsonValue* value = param.member("default");
                    value != nullptr) {
                    row.default_number = detail::number_of(*value, row.default_number);
                    row.default_flag = row.default_number != 0.0;
                }
                if (const VoxelEngine::schematic::JsonValue* value = param.member("suffix");
                    value != nullptr) {
                    row.suffix = detail::string_of(*value, "");
                }
                entry.params.push_back(std::move(row));
            }
        }
        out.entries.push_back(std::move(entry));
    }
    return true;
}

// The page, built: the rows in the page's order and the sections that group them. Every string a
// row points at lives in `strings`, a deque because a row's `string_view` must survive the next
// string being added -- a vector would move its elements and leave the views dangling.
struct Page {
    std::deque<std::string> strings;
    std::vector<farlands::ui::Row> rows;
    std::vector<farlands::ui::Section> sections;
    // The shader each row of the list page stands for, as an index into the document's entries:
    // the row's settings button opens that shader's own page. Empty on a shader's page, whose
    // rows are its uniforms and open nothing.
    std::vector<int32_t> shader_of_row;

    [[nodiscard]] std::string_view keep(std::string_view text) {
        strings.emplace_back(text);
        return strings.back();
    }
};

// One row a shader -- its switch -- grouped by kind in the registry's order. A kind with no
// shader is not a section, which is the game's own rule. The parameters are NOT here: the game
// keeps them on the shader's own page, behind the settings button its row carries
// (`build_shader_rows`, `build_shader_page`).
inline void build(const Document& document, Page& out) {
    out = Page{};
    // The rows are counted first so the vector never reallocates: a section's `rows` pointer is
    // taken once, after the last row is in.
    out.rows.reserve(document.entries.size());
    out.shader_of_row.reserve(document.entries.size());
    out.sections.reserve(document.kinds.size() + 1);

    // The kinds the file declares, then any kind a shader names that the list forgot, in the order
    // the shaders appear -- the game's own fallback.
    std::vector<Kind> kinds = document.kinds;
    for (const Entry& entry : document.entries) {
        bool seen = false;
        for (const Kind& kind : kinds) {
            if (kind.id == entry.kind) {
                seen = true;
                break;
            }
        }
        if (!seen) {
            Kind fresh;
            fresh.id = entry.kind;
            fresh.name = entry.kind;
            kinds.push_back(std::move(fresh));
        }
    }

    for (const Kind& kind : kinds) {
        const size_t first = out.rows.size();
        for (size_t e = 0; e < document.entries.size(); ++e) {
            const Entry& entry = document.entries[e];
            if (entry.kind != kind.id) continue;
            farlands::ui::Row toggle;
            toggle.key = out.keep(entry.switch_key());
            toggle.label = out.keep(entry.name);
            toggle.kind = farlands::ui::RowKind::kToggle;
            toggle.default_flag = entry.enabled;
            out.rows.push_back(toggle);
            out.shader_of_row.push_back(static_cast<int32_t>(e));
        }
        if (out.rows.size() == first) continue;
        farlands::ui::Section section;
        section.title = out.keep(kind.name);
        section.cfg_section = out.keep(kCfgSection);
        section.rows = out.rows.data() + first;
        section.row_count = out.rows.size() - first;
        out.sections.push_back(section);
    }
}

// One shader's own page: one row per uniform in the file's order, and nothing else. In
// particular no switch of its own -- that would be the same switch twice, one page apart -- and
// no heading, which is the game's own empty section title (`build_shader_page`).
inline void build_detail(const Entry& entry, Page& out) {
    out = Page{};
    out.rows.reserve(entry.params.size());
    out.sections.reserve(1);
    for (const Param& param : entry.params) {
        farlands::ui::Row row;
        row.key = out.keep(param.key);
        row.label = out.keep(param.label);
        if (param.is_bool) {
            row.kind = farlands::ui::RowKind::kToggle;
            row.default_flag = param.default_flag;
        } else {
            row.kind = farlands::ui::RowKind::kSlider;
            row.min_value = param.min_value;
            row.max_value = param.max_value;
            row.step = param.step;
            row.default_number = param.default_number;
            // The file's unit, printed after the number as the game's `make_slider(..., suffix)`
            // does (`settings_menu_widgets.cpp:110`): " px", " hz", " blocks". A bool's button
            // carries no unit, so only a slider takes one. The view points into `strings`.
            row.unit = out.keep(param.suffix);
        }
        out.rows.push_back(row);
    }
    farlands::ui::Section section;
    section.title = out.keep(std::string_view{});
    section.cfg_section = out.keep(kCfgSection);
    section.rows = out.rows.data();
    section.row_count = out.rows.size();
    out.sections.push_back(section);
}

// The page as the menu's own type, for a caller that wants to hand it to a page walker.
[[nodiscard]] inline farlands::ui::table::Page page_of(const Page& page, std::string_view title) {
    farlands::ui::table::Page out;
    out.title = title;
    out.sections = page.sections.data();
    out.section_count = page.sections.size();
    return out;
}

// --- the [shaders] block of the settings file ---------------------------------
//
// The game writes one `[shaders]` section: a key a line, `<id>_enabled` and `<id>_<uniform>`
// (`settings_menu_save.cpp:90-112`), and the game restores it when the page is built. V1's
// settings file is flat -- `section/key=value` -- but these rows have no table entry to own
// them, so they keep the game's own shape in a block at the end of the file: a header line and
// `key=value` lines. Two functions, so the writer and the reader cannot drift, and a test can
// round-trip them without a menu.
struct CfgRow {
    std::string key;
    std::string text;
};

// The block's text: the header, then one line a row, in the order the caller gives them (the
// page's own). Empty rows still write the header, so a page with nothing in it is a block a
// reader can tell apart from a file with no block at all.
[[nodiscard]] inline std::string format_cfg(const std::vector<CfgRow>& rows) {
    std::string text = "[";
    text += kCfgSection;
    text += "]\n";
    for (const CfgRow& row : rows) {
        text += row.key;
        text += '=';
        text += row.text;
        text += '\n';
    }
    return text;
}

// Every `key=value` inside the `[shaders]` block, in file order. A file without the block
// answers nothing; a line outside the block is somebody else's and is not read here.
inline void parse_cfg(std::string_view text, std::vector<CfgRow>& out) {
    const auto trim = [](std::string_view raw) {
        size_t first = 0;
        size_t last = raw.size();
        while (first < last && (raw[first] == ' ' || raw[first] == '\t' || raw[first] == '\r')) {
            ++first;
        }
        while (last > first &&
               (raw[last - 1] == ' ' || raw[last - 1] == '\t' || raw[last - 1] == '\r')) {
            --last;
        }
        return raw.substr(first, last - first);
    };
    bool inside = false;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        const std::string_view line = trim(end == std::string_view::npos
                                               ? text.substr(start)
                                               : text.substr(start, end - start));
        if (!line.empty()) {
            if (line.front() == '[') {
                // A header: the shaders block opens here, and any other one closes it.
                inside = line == "[" + std::string(kCfgSection) + "]";
            } else if (inside && line.front() != '#') {
                const size_t equals = line.find('=');
                if (equals != std::string_view::npos) {
                    const std::string_view key = trim(line.substr(0, equals));
                    const std::string_view value = trim(line.substr(equals + 1));
                    if (!key.empty()) {
                        out.push_back(CfgRow{std::string(key), std::string(value)});
                    }
                }
            }
        }
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
}

}  // namespace farlands::ui::shaders_page

#endif  // FARLANDS_UI_SHADERS_PAGE_HPP
