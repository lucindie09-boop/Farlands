#include "godot_bindings/nav_trace.hpp"

#include "godot_bindings/nav_trace_internal.hpp"

#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace godot;

namespace {

String join(const std::vector<String>& parts, const String& separator) {
    String out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out += separator;
        out += parts[i];
    }
    return out;
}

String when(int64_t unix_time) {
    if (unix_time <= 0) return String("unknown");
    Time* time = Time::get_singleton();
    if (time == nullptr) return String("unknown");
    return time->get_datetime_string_from_unix_time(unix_time, true);
}

// One file as a reader can tell two builds apart by: the hash of what is in it, and when it was
// last written. A hash alone cannot say "the DLL I just built"; a timestamp alone cannot say "the
// DLL whose source I am reading".
String stamp(const String& path) {
    const String digest = FileAccess::get_sha256(path);
    if (digest.is_empty()) return String("unreadable");
    return digest.substr(0, 8) + String(" ") +
           when(static_cast<int64_t>(FileAccess::get_modified_time(path)));
}

Array tail_of(const std::vector<String>& lines, int32_t count) {
    Array out;
    const int32_t size = static_cast<int32_t>(lines.size());
    for (int32_t i = std::max(size - count, 0); i < size; ++i) out.push_back(lines[i]);
    return out;
}

} // namespace

// The session's own provenance: the engine, and every extension library Godot could see. Nothing
// here is guessed -- a missing file prints as such rather than as a zero, since "the DLL is not
// where I think" is exactly the thing this is for.
Array NavTrace::build_provenance() const {
    Array out;
    Engine* engine = Engine::get_singleton();
    const Dictionary version = engine != nullptr ? engine->get_version_info() : Dictionary();
    out.push_back(String("engine ") + String(version.get("string", "?")));
    const Ref<DirAccess> dir = DirAccess::open(String("res://bin"));
    if (!dir.is_valid()) {
        out.push_back(String("library n/a (res://bin is not readable in this build)"));
        return out;
    }
    const PackedStringArray files = dir->get_files();
    for (int64_t i = 0; i < files.size(); ++i) {
        const String& file = files[i];
        if (file.begins_with("~")) continue;
        if (!(file.ends_with(".dll") || file.ends_with(".so") || file.ends_with(".dylib"))) {
            continue;
        }
        out.push_back(String("library ") + stamp(String("res://bin/") + file) +
                      String("  res://bin/") + file);
    }
    return out;
}

// The player's position and the nearest goblins' state, once a second. A goblin is asked for its
// own line (`trace_state`), so the recorder needs to know nothing about how a mob works.
void NavTrace::sample() {
    SceneTree* tree = get_tree();
    if (tree == nullptr) return;
    String at = String("none");
    Node* scene = tree->get_current_scene();
    Vector3 origin;
    if (scene != nullptr) {
        Node3D* body = Object::cast_to<Node3D>(scene->get_node_or_null(NodePath("Player")));
        if (body != nullptr) {
            at = nav_trace::cell_text(body->get_global_position());
            origin = body->get_global_position();
        }
    }
    const Array goblins = tree->get_nodes_in_group(StringName("goblin"));
    std::vector<double> dists(static_cast<size_t>(goblins.size()),
                              std::numeric_limits<double>::infinity());
    for (int64_t i = 0; i < goblins.size(); ++i) {
        Node3D* other = Object::cast_to<Node3D>(goblins[i]);
        if (other != nullptr) {
            dists[static_cast<size_t>(i)] = other->get_global_position().distance_squared_to(origin);
        }
    }
    // The nearest kSampleGoblins to the player. Distances go in a flat array and the cutoff is the
    // kSampleGoblins-th smallest, found by a native sort, so choosing is N reads and no script
    // comparisons; only the chosen few pay for `trace_state`.
    double cutoff = std::numeric_limits<double>::infinity();
    if (goblins.size() > kSampleGoblins) {
        std::vector<double> sorted = dists;
        std::sort(sorted.begin(), sorted.end());
        cutoff = sorted[static_cast<size_t>(kSampleGoblins - 1)];
    }
    std::vector<String> parts;
    parts.push_back(nav_trace::pad_left(nav_trace::fixed(now(), 2), 7) + "s player=" + at);
    int32_t written = 0;
    for (int64_t i = 0; i < goblins.size(); ++i) {
        if (written >= kSampleGoblins) break;
        Node* other = Object::cast_to<Node>(goblins[i]);
        if (other == nullptr || dists[static_cast<size_t>(i)] > cutoff) continue;
        if (!other->has_method("trace_state")) continue;
        parts.push_back(UtilityFunctions::str(other->call("trace_state")));
        ++written;
    }
    if (goblins.size() > written) {
        parts.push_back(String("(+") + String::num_int64(goblins.size() - written) +
                        " more goblins not sampled)");
    }
    String line = parts.front();
    for (size_t i = 1; i < parts.size(); ++i) line += String(" | ") + parts[i];
    append_line(samples_, line);
}

// The session is over: write it out, and say where it went with the tail of it. `_exit_tree` is the
// last moment the tree is still whole, so this is where a session-end report belongs.
void NavTrace::_exit_tree() {
    if (is_muted()) return;
    write_trace();
}

void NavTrace::write_trace() {
    // The session's provenance, made here because this is the only place it is read.
    const Array header = build_provenance();
    std::vector<String> lines;
    lines.push_back(String("# Farlands nav trace"));
    String summary("plans ");
    summary += String::num_int64(plans_);
    summary += ": found ";
    summary += String::num_int64(found_);
    summary += ", truncated ";
    summary += String::num_int64(truncated_);
    summary += ", failed ";
    summary += String::num_int64(failed_);
    lines.push_back(summary);
    if (!drops_.is_empty()) {
        std::vector<String> dropped;
        const Array keys = drops_.keys();
        for (int64_t i = 0; i < keys.size(); ++i) {
            const Variant& reason = keys[i];
            dropped.push_back(UtilityFunctions::str(reason) + String(" ") +
                              String::num_int64(int64_t(drops_[reason])));
        }
        lines.push_back(String("route drops: ") + join(dropped, String(", ")));
    }
    for (int64_t i = 0; i < header.size(); ++i) lines.push_back(header[i]);
    lines.push_back(String(""));
    lines.push_back(String("# events -- plans asked for and answered, and the chase's own decisions"));
    for (const String& line : events_) lines.push_back(line);
    lines.push_back(String(""));
    lines.push_back(String("# player -- every step: exact feet, the cell, the step since the last "
                           "line, and the 3x3 of column tops around the feet"));
    lines.push_back(String("#   rows are z-1, z, z+1 and columns x-1, x, x+1; 0 = the floor under "
                           "the feet, 1 = a block at the feet's level, -1 = a hole one deep, X = "
                           "nothing in reach"));
    for (const String& line : player_lines_) lines.push_back(line);
    lines.push_back(String(""));
    lines.push_back(String("# samples -- once a second: the player, then every goblin"));
    for (const String& line : samples_) lines.push_back(line);

    DisplayServer* display = DisplayServer::get_singleton();
    const bool headless = display != nullptr && display->get_name() == String("headless");
    const String path = headless ? String(kTracePathHeadless) : String(kTracePath);
    const Ref<FileAccess> out = FileAccess::open(path, FileAccess::WRITE);
    if (!out.is_valid()) {
        UtilityFunctions::print(String("NavTrace: could not write ") + path + String(" (") +
                                UtilityFunctions::error_string(FileAccess::get_open_error()) +
                                String(")"));
        return;
    }
    for (const String& line : lines) out->store_line(line);
    out->close();

    String banner("--- Farlands nav trace: ");
    banner += String::num_int64(plans_);
    banner += " plans, found ";
    banner += String::num_int64(found_);
    banner += ", truncated ";
    banner += String::num_int64(truncated_);
    banner += ", failed ";
    banner += String::num_int64(failed_);
    banner += " ---";
    UtilityFunctions::print(banner);
    for (int64_t i = 0; i < header.size(); ++i) UtilityFunctions::print(header[i]);
    ProjectSettings* settings = ProjectSettings::get_singleton();
    const String global = settings != nullptr ? settings->globalize_path(path) : path;
    UtilityFunctions::print(String("full trace: ") + global);
    const Array event_tail = tail_of(events_, kConsoleTail);
    for (int64_t i = 0; i < event_tail.size(); ++i) UtilityFunctions::print(event_tail[i]);
    const Array sample_tail = tail_of(samples_, kConsoleSamples);
    for (int64_t i = 0; i < sample_tail.size(); ++i) UtilityFunctions::print(sample_tail[i]);
}
