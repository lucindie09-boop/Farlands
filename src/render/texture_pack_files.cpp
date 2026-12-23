// The on-disk half of a texture pack. See texture_pack_files.hpp for why it exists.

#include "render/texture_pack_files.hpp"

#include "core/json_file.hpp"
#include "core/platform.hpp"

#include <cstdint>
#include <string>

namespace VoxelEngine {
namespace texture_packs {

namespace {

using VoxelEngine::schematic::JsonValue;

std::string text_or(const JsonValue& object, const char* key, const std::string& fallback) {
    const JsonValue* value = object.member(key);
    if (value == nullptr || !value->is_string()) return fallback;
    return value->as_string();
}

int number_or(const JsonValue& object, const char* key, int fallback) {
    const JsonValue* value = object.member(key);
    if (value == nullptr || !value->is_number()) return fallback;
    return static_cast<int>(value->as_number());
}

} // namespace

std::optional<Pack> read_one(farlands::Platform& platform, const std::string& pack_dir,
                             std::string* error) {
    if (error != nullptr) error->clear();
    const std::string root = pack_dir + "/";
    std::string text;
    if (!platform.read_text(root + "pack.json", text)) return std::nullopt;

    JsonValue document;
    std::string parse_error;
    if (!json_detail::parse_object_text(text, document, &parse_error)) {
        if (error != nullptr) *error = parse_error.empty() ? "pack.json is not an object" : parse_error;
        return std::nullopt;
    }

    Pack pack;
    const std::string folder = pack_dir.substr(pack_dir.find_last_of("/\\") == std::string::npos
                                                   ? 0
                                                   : pack_dir.find_last_of("/\\") + 1);
    pack.name = text_or(document, "name", folder);
    pack.root_dir = root;
    pack.schema = number_or(document, "schema", 1);
    pack.min_supported = number_or(document, "min_supported", 1);
    pack.max_supported = number_or(document, "max_supported", pack.schema);
    pack.base_resolution = number_or(document, "base_resolution", 16);
    pack.author = text_or(document, "author", "");
    return pack;
}

std::vector<Pack> list(farlands::Platform& platform, const std::string& root) {
    std::vector<Pack> packs;
    std::vector<std::string> names;
    if (!platform.list_directory(root, names)) return packs;
    for (const std::string& name : names) {
        std::string dir = root + "/";
        dir += name;
        const farlands::FileStat stat = platform.stat(dir);
        if (!stat.exists || !stat.is_dir) continue;
        const std::optional<Pack> pack = read_one(platform, dir);
        if (pack.has_value()) packs.push_back(*pack);
    }
    return packs;
}

std::optional<std::string> pack_texture_path(farlands::Platform& platform, const Pack& pack,
                                             const std::string& texture_name) {
    std::string path = pack.root_dir;
    path += "assets/textures/";
    path += texture_name;
    path += ".png";
    if (platform.stat(path).exists) return path;
    return std::nullopt;
}

std::string resolve_face(farlands::Platform& platform, const Pack* pack,
                         const std::string& texture_name, const std::string& builtin_root) {
    if (pack != nullptr) {
        const std::optional<std::string> path = pack_texture_path(platform, *pack, texture_name);
        if (path.has_value()) return *path;
    }
    std::string path = builtin_root;
    path += "/";
    path += texture_name;
    path += ".png";
    return path;
}

} // namespace texture_packs
} // namespace VoxelEngine
