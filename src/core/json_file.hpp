#ifndef FARLANDS_JSON_FILE_HPP
#define FARLANDS_JSON_FILE_HPP

// -----------------------------------------------------------------------------
// Reading a config file without the engine.
//
// `core/json_config.hpp` is the field reader every data loader shares; the
// client reads the bytes through the platform's file interface, which is the
// right answer inside the game and the wrong one everywhere else: the terrain
// tools, the test binary and the fuzz harnesses link no engine, so the worldgen
// loaders could not be exercised there and their parsing was compiled out
// behind a define. This is the same job with nothing behind it but the C
// library, so one loader serves every caller.
//
// The split matters at the call site too. A path is read from disk here; the
// client reads `data/*.json` through the platform interface instead, because a
// packaged build keeps those files inside its pack where a plain file read
// cannot reach them. Both paths hand the loader the same bytes.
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
    for (;;) {
        const size_t got = std::fread(buffer, 1, sizeof(buffer), file);
        if (got == 0) break;
        out.append(buffer, got);
        // A short read means EOF or an error, and either sets a stream state a
        // further fread would be called in -- so stop here rather than looping.
        if (got < sizeof(buffer)) break;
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

// Parses a document with no opinion about the root, because not every one of them
// is an object: `data/block_definitions.json` is an ARRAY of block entries, which
// is the reason `parse_object` cannot be its reader and the reason
// `block_types_load.cpp` reads that file through the engine's JSON today. The
// caller checks `is_object()` / `is_array()` and says which it wanted.
//
// The offset and the reason come back from minimal_json's own error string, so a
// typo in a hand-edited data file is named by where it is, not by "parse failed".
inline bool parse_document(const char* text, size_t length, schematic::JsonValue& out,
                           std::string* error = nullptr) {
    if (text == nullptr) {
        return false;
    }
    return schematic::parse_json(text, length, out, error);
}

// The whole job a data reader does: read the bytes, parse them, and hand back the
// root whatever it is. A missing file and a malformed one are both false; the
// error string tells them apart, and `error` is left empty for a read failure.
inline bool read_json_document(const std::string& path, schematic::JsonValue& out,
                               std::string* error = nullptr) {
    std::string text;
    if (!read_text_file(path, text)) {
        return false;
    }
    return parse_document(text.data(), text.size(), out, error);
}

// The client-side twin of the disk read: the client hands the same bytes in
// from the platform's file interface, which is what reaches the files inside a
// packaged build's pack.
inline bool parse_object_text(const std::string& text, schematic::JsonValue& out,
                              std::string* error = nullptr) {
    return parse_document(text.data(), text.size(), out, error) && out.is_object();
}

} // namespace json_detail
} // namespace VoxelEngine

#endif // FARLANDS_JSON_FILE_HPP
