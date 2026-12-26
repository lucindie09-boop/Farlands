#include "ui/item_names.hpp"

#include "schematic/minimal_json.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>

namespace VoxelEngine {
namespace {

[[nodiscard]] std::string lowered(const std::string& text) {
    std::string out = text;
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

} // namespace

std::string title_case(const std::string& text) {
    std::string out;
    std::size_t i = 0;
    bool first = true;
    while (i < text.size()) {
        // `text.split(" ", false)` in the script: runs of spaces are dropped, not
        // preserved, so "a  b" is two words and not three.
        while (i < text.size() && text[i] == ' ') {
            ++i;
        }
        const std::size_t start = i;
        while (i < text.size() && text[i] != ' ') {
            ++i;
        }
        if (i == start) {
            break;
        }
        if (!first) {
            out.push_back(' ');
        }
        first = false;
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(text[start]))));
        out.append(text, start + 1, i - start - 1);
    }
    return out;
}

std::string name_for(int32_t block_id, const std::string& raw,
                     const std::unordered_map<std::string, std::string>& display) {
    std::string base = raw;
    if (base.empty() || lowered(base) == "air") {
        base = "block " + std::to_string(block_id);
    }
    const auto found = display.find(base);
    std::string text = found == display.end() ? base : found->second;
    // The underscores are the registry's separator and never a player's: they go
    // before the title case, so a display override carrying one reads the same way.
    std::replace(text.begin(), text.end(), '_', ' ');
    return title_case(text);
}

std::unordered_map<std::string, std::string> parse_display_names(const std::string& json) {
    std::unordered_map<std::string, std::string> display;
    schematic::JsonValue root;
    if (!schematic::parse_json(json, root) || !root.is_object()) {
        return display;
    }
    const schematic::JsonValue* items = root.member("items");
    if (items == nullptr || !items->is_array()) {
        return display;
    }
    for (const schematic::JsonValue& entry : items->items()) {
        if (!entry.is_object()) {
            continue;
        }
        const schematic::JsonValue* name = entry.member("name");
        const schematic::JsonValue* shown = entry.member("display");
        if (name != nullptr && shown != nullptr && name->is_string() && shown->is_string()) {
            display[name->as_string()] = shown->as_string();
        }
    }
    return display;
}

} // namespace VoxelEngine
