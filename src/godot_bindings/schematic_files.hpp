#ifndef FARLANDS_GODOT_BINDINGS_SCHEMATIC_FILES_HPP
#define FARLANDS_GODOT_BINDINGS_SCHEMATIC_FILES_HPP

#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/string.hpp>

// Where build files live, in ONE place, native. Replaces scripts/schematic_files.gd.
//
// `/paste <name>` and the wand's menu have to agree about all of it: which folders are
// searched, in what order, which extensions a bare name is tried with, and which files are
// listed as available. Two copies of that would drift the first time a folder is added, and
// the symptom would be a file the menu shows but the command cannot open (or the reverse).
//
// Static, so a caller uses it without instancing anything:
//
//     const String path = SchematicFiles::resolve("church");
//     const PackedStringArray names = SchematicFiles::list();
//
// The folders, most specific first: `res://schematics/` is the project's own folder (what
// ships with the game), `user://schematics/` is the player's, and the project root and user
// root are searched last so a file dropped next to project.godot still resolves. A bare name
// is tried with `.schematic`, then `.schem`, then `.nbt`.
class SchematicFiles : public godot::Object {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(SchematicFiles, godot::Object)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // The path a name opens to, or "" when nothing matches. A path that already exists is
    // used as given, so an absolute res:// or user:// path works too.
    [[nodiscard]] static godot::String resolve(const godot::String& name);

    // Every build file the folders hold, as bare file names, sorted.
    [[nodiscard]] static godot::PackedStringArray list();

    // The bytes of a build file, empty when it cannot be read.
    [[nodiscard]] static godot::PackedByteArray read(const godot::String& name);

    // A label for the menu: the file name without its extension, which is the part that
    // tells one build from another.
    [[nodiscard]] static godot::String display_name(const godot::String& file_name);

    static void _bind_methods();
};

#endif // FARLANDS_GODOT_BINDINGS_SCHEMATIC_FILES_HPP
