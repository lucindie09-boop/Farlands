// `data/changelog.json` for the title's patch card. See `changelog.hpp`.

#include "ui/changelog.hpp"

#include "core/json_file.hpp"

namespace farlands {
namespace ui {
namespace {

// The one shape rule, shared by the text and the file entry points: an object with a
// string version and an array of string entries. The entries are capped, not refused.
[[nodiscard]] bool fill_from_root(const VoxelEngine::schematic::JsonValue& root,
                                  Changelog& out) {
    out = Changelog{};
    if (!root.is_object()) {
        return false;
    }
    const VoxelEngine::schematic::JsonValue* version = root.member("version");
    const VoxelEngine::schematic::JsonValue* entries = root.member("entries");
    if (version == nullptr || !version->is_string() || entries == nullptr ||
        !entries->is_array()) {
        return false;
    }
    out.version = version->as_string();
    for (const VoxelEngine::schematic::JsonValue& item : entries->items()) {
        if (!item.is_string()) {
            return false;
        }
        if (out.entries.size() < kMaxChangelogEntries) {
            out.entries.push_back(item.as_string());
        }
    }
    return true;
}

} // namespace

bool parse_changelog(const std::string& text, Changelog& out) {
    VoxelEngine::schematic::JsonValue root;
    std::string error;
    if (!VoxelEngine::json_detail::parse_document(text.data(), text.size(), root, &error)) {
        out = Changelog{};
        return false;
    }
    return fill_from_root(root, out);
}

bool load_changelog(const std::string& path, Changelog& out) {
    VoxelEngine::schematic::JsonValue root;
    std::string error;
    if (!VoxelEngine::json_detail::read_json_document(path, root, &error)) {
        out = Changelog{};
        return false;
    }
    return fill_from_root(root, out);
}

} // namespace ui
} // namespace farlands
