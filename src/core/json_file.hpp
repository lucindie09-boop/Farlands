#ifndef FARLANDS_JSON_FILE_HPP
#define FARLANDS_JSON_FILE_HPP

// -----------------------------------------------------------------------------
// Reading a config file without the engine.
//
// `core/json_config.hpp` reads through `godot::FileAccess`, which is the right
// answer inside the game and the wrong one everywhere else: the terrain tools,
// the test binary and the fuzz harnesses link no engine, so the worldgen
// loaders could not be exercised there and their parsing was compiled out
// behind a define. This is the same job with nothing behind it but the C
// library, so one loader serves every caller.
//
// The split matters at the call site too. A path is read from disk here; the
// game reads `data/*.json` through `FileAccess` instead, because an exported
// build keeps those files inside the .pck where a plain file read cannot reach
// them. Both paths hand the loader the same bytes.
// -----------------------------------------------------------------------------

#include <cstddef>
#include <cstdio>
#include <string>

#include "schematic/minimal_json.hpp"

namespace VoxelEngine {
namespace json_detail {

// Whole file as bytes. False when it cannot be opened or the read failed part
// way, which the loaders report as "no overrides" rather than as valid empty
// data.
inline bool read_text_file(const std::string& path, std::string& out) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return false;
    }
    out.clear();
    char buffer[4096];
    size_t got = 0;
    while ((got = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        out.append(buffer, got);
    }
    const bool ok = std::ferror(file) == 0;
    std::fclose(file);
    return ok;
}

// Parses a document whose root must be an object, which is what every config
// file here is. A non-object root is a malformed file, not an empty one.
inline bool parse_object(const char* text, size_t length, schematic::JsonValue& out) {
    if (text == nullptr) {
        return false;
    }
    return schematic::parse_json(text, length, out) && out.is_object();
}

} // namespace json_detail
} // namespace VoxelEngine

#endif // FARLANDS_JSON_FILE_HPP
