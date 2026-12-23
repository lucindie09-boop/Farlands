// /paste: the build files from other tools, placed where the crosshair is. Split from
// chat_commands_world.cpp because the command's own reporting is longer than the rest of
// the world commands together, and each line of it is a number the player has to be able
// to trust.

#include "godot_bindings/chat.hpp"

#include "godot_bindings/chat_internal.hpp"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/vector3i.hpp>

using namespace godot;
namespace detail = chat_detail;

void Chat::command_paste(const PackedStringArray& parts) {
    if (parts.size() < 2) {
        add_message("Usage: /paste <file> [fluids] [gaps] [air] [strict]", detail::color_error(),
                    detail::no_spot(), String());
        add_message("       /paste undo - put the last paste back", detail::color_error(),
                    detail::no_spot(), String());
        add_message("       /paste list - show the build files in the schematics folders",
                    detail::color_error(), detail::no_spot(), String());
        add_message("The build's bottom corner goes where you are looking.", detail::color_system(),
                    detail::no_spot(), String());
        return;
    }
    Node* manager = chunk_manager();
    if (manager == nullptr) {
        add_message("World not available.", detail::color_error(), detail::no_spot(), String());
        return;
    }
    const String verb = String(parts[1]).to_lower();
    if (verb == "list") {
        const PackedStringArray files = list_schematic_files();
        if (files.is_empty()) {
            add_message("No build files found (put them in res://schematics/ or user://schematics/).",
                        detail::color_error(), detail::no_spot(), String());
            return;
        }
        add_message(String::num_int64(files.size()) + String(" build file") +
                        (files.size() == 1 ? String() : String("s")) + String(":"),
                    detail::color_system(), detail::no_spot(), String());
        for (int i = 0; i < files.size(); ++i) {
            add_message(String("  ") + String(files[i]), detail::color_system(),
                        detail::no_spot(), String());
        }
        return;
    }
    if (verb == "undo") {
        const Dictionary undone = manager->call("undo_paste");
        if (static_cast<bool>(undone.get("ok", false))) {
            add_message(String("Paste undone: ") +
                            String::num_int64(static_cast<int64_t>(undone.get("cells", 0))) +
                            String(" cells restored in ") +
                            String::num_int64(static_cast<int64_t>(undone.get("chunks", 0))) +
                            String(" chunks."),
                        detail::color_success(), detail::no_spot(), String());
            // A build wide enough to reach past the streaming frontier can have cells whose
            // chunk was evicted since the paste. They are still in the record, so another
            // /paste undo finishes it.
            const int64_t stuck = static_cast<int64_t>(undone.get("unloaded", 0));
            if (stuck > 0) {
                add_message(String("  ") + String::num_int64(stuck) +
                                String(" cells could not be reached: their chunk is not loaded. "
                                       "Run /paste undo again."),
                            detail::color_error(), detail::no_spot(), String());
            }
        } else {
            add_message("Nothing to undo.", detail::color_error(), detail::no_spot(), String());
        }
        return;
    }

    // Options are plain words so the command stays typeable.
    bool fluids = false;
    bool replace_solid = true;
    bool write_air = false;
    bool substitutes = true;
    for (int i = 2; i < parts.size(); ++i) {
        const String option = String(parts[i]).to_lower();
        if (option == "fluids") {
            fluids = true;
        } else if (option == "gaps") {
            replace_solid = false;
        } else if (option == "air") {
            write_air = true;
        } else if (option == "strict") {
            substitutes = false;
        } else {
            add_message(String("Unknown option: ") + String(parts[i]) +
                            String(" (fluids, gaps, air, strict)"),
                        detail::color_error(), detail::no_spot(), String());
            return;
        }
    }

    const String& file_name = parts[1];
    const String path = resolve_paste_path(file_name);
    if (path.is_empty()) {
        add_message(String("No such file: ") + file_name +
                        String(" (try /paste list; looked in the project and user://, and in "
                               "their schematics folders)"),
                    detail::color_error(), detail::no_spot(), String());
        return;
    }
    const PackedByteArray bytes = FileAccess::get_file_as_bytes(path);
    if (bytes.is_empty()) {
        add_message(String("Could not read ") + path, detail::color_error(), detail::no_spot(),
                    String());
        return;
    }

    // Anchor on the block the crosshair is against, so where you look is where the corner
    // goes; standing on nothing, use your own feet.
    Node3D* body = Object::cast_to<Node3D>(player_controller_);
    const Vector3 feet = body != nullptr ? body->get_global_position() : Vector3();
    Vector3i anchor(feet.floor());
    const Dictionary aim = manager->call("raycast_from_camera", 6.0);
    if (static_cast<bool>(aim.get("success", false))) {
        const Vector3 spot = aim.get("place_position", feet);
        anchor = Vector3i(spot.floor());
    }

    Dictionary options;
    options["fluids"] = fluids;
    options["replace_solid"] = replace_solid;
    options["write_air"] = write_air;
    options["substitutes"] = substitutes;
    options["max_cells"] = detail::kPasteMaxCells;
    const Dictionary result =
        manager->call("paste_schematic", bytes, anchor.x, anchor.y, anchor.z, options);
    if (!static_cast<bool>(result.get("ok", false))) {
        add_message(String("Paste failed: ") +
                        static_cast<String>(result.get("error", String("unknown error"))),
                    detail::color_error(), detail::no_spot(), String());
        return;
    }

    add_message(String("Pasted ") + file_name + String(" (") +
                    String::num_int64(static_cast<int64_t>(result.get("file_width", 0))) +
                    String("x") +
                    String::num_int64(static_cast<int64_t>(result.get("file_height", 0))) +
                    String("x") +
                    String::num_int64(static_cast<int64_t>(result.get("file_length", 0))) +
                    String(", ") +
                    static_cast<String>(result.get("format", String("unknown format"))) +
                    String(") at ") + String::num_int64(anchor.x) + String(", ") +
                    String::num_int64(anchor.y) + String(", ") + String::num_int64(anchor.z),
                detail::color_success(), detail::no_spot(), String());
    add_message(String("  ") +
                    String::num_int64(static_cast<int64_t>(result.get("cells", 0))) +
                    String(" cells written, ") +
                    String::num_int64(static_cast<int64_t>(result.get("substituted", 0))) +
                    String(" stand-ins, ") +
                    String::num_int64(static_cast<int64_t>(result.get("chunks", 0))) +
                    String(" chunks"),
                detail::color_system(), detail::no_spot(), String());
    const int64_t covered = static_cast<int64_t>(result.get("covered", 0));
    if (covered > 0) {
        add_message(String("  ") + String::num_int64(covered) +
                        String(" cells left alone (gaps only)"),
                    detail::color_system(), detail::no_spot(), String());
    }
    // Liquids land either way: still by default (the block the sea is made of, which never
    // ticks, so a pasted lake does not run downhill), or as the live source `fluids` asks for.
    const int64_t stilled = static_cast<int64_t>(result.get("stilled", 0));
    if (stilled > 0) {
        add_message(String("  ") + String::num_int64(stilled) +
                        String(" liquid cells placed still (add \"fluids\" to place the running "
                               "kind)"),
                    detail::color_system(), detail::no_spot(), String());
    }
    // Cells whose chunk was not loaded are not dropped: the engine asks for those chunks and
    // writes the cells as they arrive.
    const int64_t waiting = static_cast<int64_t>(result.get("pending_cells", 0));
    if (waiting > 0) {
        const int64_t queued = static_cast<int64_t>(result.get("queued_chunks", 0));
        add_message(String("  ") + String::num_int64(waiting) + String(" cells are waiting for ") +
                        String::num_int64(queued) + String(" chunk") +
                        (queued == 1 ? String() : String("s")) + String(" to generate"),
                    detail::color_system(), detail::no_spot(), String());
        add_message("  they will land as those chunks load; /paste undo cancels the rest",
                    detail::color_system(), detail::no_spot(), String());
    }
    const int64_t left_out = static_cast<int64_t>(result.get("skipped", 0)) +
                             static_cast<int64_t>(result.get("unknown", 0)) +
                             static_cast<int64_t>(result.get("declined_fluid", 0)) +
                             static_cast<int64_t>(result.get("declined_substitute", 0)) +
                             static_cast<int64_t>(result.get("unresolved", 0));
    if (left_out > 0) {
        add_message(String("  ") + String::num_int64(left_out) +
                        String(" cells have no counterpart here (unknown ") +
                        String::num_int64(static_cast<int64_t>(result.get("unknown", 0))) +
                        String(", skipped ") +
                        String::num_int64(static_cast<int64_t>(result.get("skipped", 0))) +
                        String(", liquids ") +
                        String::num_int64(static_cast<int64_t>(result.get("declined_fluid", 0))) +
                        String(")"),
                    detail::color_system(), detail::no_spot(), String());
    }
    add_message("  /paste undo to put it back", detail::color_system(), detail::no_spot(),
                String());
}
