#include "worldgen/vegetation_config.hpp"

#include "core/json_file.hpp"

#include <cstdio>
#include <string>

namespace VoxelEngine {

namespace {

using schematic::JsonValue;

// Optional int read with a fallback (defaults already applied). A quoted int is
// accepted, because the engine's Variant coerced one and a hand-edited file with
// "25" used to load.
int32_t read_int(const JsonValue* parent, const char* key, int32_t fallback) {
    if (parent == nullptr) {
        return fallback;
    }
    const JsonValue* value = parent->member(std::string(key));
    if (value == nullptr) {
        return fallback;
    }
    if (value->is_number()) {
        return static_cast<int32_t>(value->as_integer());
    }
    if (value->is_string()) {
        char* end = nullptr;
        const long parsed = std::strtol(value->as_string().c_str(), &end, 10);
        if (end != value->as_string().c_str() && *end == '\0') {
            return static_cast<int32_t>(parsed);
        }
    }
    return fallback;
}

} // namespace

bool VegetationConfig::load(const std::string& json_path) {
    std::string text;
    if (!json_detail::read_text_file(json_path, text)) {
        return false;
    }
    return load_from_text(text.data(), text.size());
}

bool VegetationConfig::load_from_text(const char* text, size_t length) {
    JsonValue root;
    if (!json_detail::parse_object(text, length, root)) {
        return false;
    }

    tree_trunk_height = read_int(&root, "tree_trunk_height", tree_trunk_height);

    const JsonValue* hills_value = root.member("hills");
    if (hills_value != nullptr && hills_value->is_object()) {
        hills.chunk_chance_pct = read_int(hills_value, "chunk_chance_pct", hills.chunk_chance_pct);
        hills.spacing_radius   = read_int(hills_value, "spacing_radius", hills.spacing_radius);
    }

    return true;
}

} // namespace VoxelEngine
