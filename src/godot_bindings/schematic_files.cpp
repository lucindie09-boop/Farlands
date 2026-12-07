#include "godot_bindings/schematic_files.hpp"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <vector>

using namespace godot;

namespace {

// The folders, most specific first, then the two roots as a fallback.
constexpr const char* kDirs[] = {"res://schematics/", "user://schematics/"};
constexpr const char* kFallbackDirs[] = {"res://", "user://"};
// What a bare name is tried with, in this order, and what counts as a build file in a
// listing.
constexpr const char* kExtensions[] = {"schematic", "schem", "nbt"};

[[nodiscard]] bool is_extension(const String& lower) {
    for (const char* extension : kExtensions) {
        if (lower == String(extension)) {
            return true;
        }
    }
    return false;
}

// Append one folder's build files to `found`, skipping a name already there: the roots are
// searched after `schematics/`, and a file in both would otherwise be listed twice.
void add_listing(const String& prefix, PackedStringArray& found) {
    const Ref<DirAccess> dir = DirAccess::open(prefix);
    if (dir.is_null()) {
        return;
    }
    dir->list_dir_begin();
    String entry = dir->get_next();
    while (!entry.is_empty()) {
        if (!dir->current_is_dir() && is_extension(entry.get_extension().to_lower()) &&
            !found.has(entry)) {
            found.append(entry);
        }
        entry = dir->get_next();
    }
    dir->list_dir_end();
}

} // namespace

String SchematicFiles::resolve(const String& name) {
    if (name.is_empty()) {
        return String();
    }
    if (FileAccess::file_exists(name)) {
        return name;
    }
    std::vector<String> candidates;
    candidates.push_back(name);
    // A name that already ends in an extension we know is not given a second one; anything
    // else is tried with each in turn.
    if (!is_extension(name.get_extension().to_lower())) {
        for (const char* extension : kExtensions) {
            candidates.push_back(name + String(".") + String(extension));
        }
    }
    for (const String& candidate : candidates) {
        for (const char* prefix : kDirs) {
            const String path = String(prefix) + candidate;
            if (FileAccess::file_exists(path)) {
                return path;
            }
        }
        for (const char* prefix : kFallbackDirs) {
            const String path = String(prefix) + candidate;
            if (FileAccess::file_exists(path)) {
                return path;
            }
        }
    }
    return String();
}

PackedStringArray SchematicFiles::list() {
    PackedStringArray found;
    for (const char* prefix : kDirs) {
        add_listing(String(prefix), found);
    }
    for (const char* prefix : kFallbackDirs) {
        add_listing(String(prefix), found);
    }
    found.sort();
    return found;
}

PackedByteArray SchematicFiles::read(const String& name) {
    const String path = resolve(name);
    if (path.is_empty()) {
        return PackedByteArray();
    }
    return FileAccess::get_file_as_bytes(path);
}

String SchematicFiles::display_name(const String& file_name) {
    const String base = file_name.get_file();
    const int64_t dot = base.rfind(".");
    // A leading dot is a hidden file, not an extension.
    return dot <= 0 ? base : base.substr(0, dot);
}

void SchematicFiles::_bind_methods() {
    ClassDB::bind_static_method("SchematicFiles", D_METHOD("resolve", "name"),
                                &SchematicFiles::resolve);
    ClassDB::bind_static_method("SchematicFiles", D_METHOD("list"), &SchematicFiles::list);
    ClassDB::bind_static_method("SchematicFiles", D_METHOD("read", "name"),
                                &SchematicFiles::read);
    ClassDB::bind_static_method("SchematicFiles", D_METHOD("display_name", "file_name"),
                                &SchematicFiles::display_name);
}
