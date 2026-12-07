#include "godot_bindings/nav_trace.hpp"

#include "godot_bindings/nav_trace_internal.hpp"

#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
// The session's own claim flag: several goblins spawn on one frame and only the first may install
// a recorder. A plain bool at function scope, not a godot type (see AGENTS.md).
bool& claimed_flag() {
    static bool claimed = false;
    return claimed;
}

// Set by a probe that builds its own recorder: `user://nav_trace.txt` is one name, and the
// player's last chase lives in it.
bool& muted_flag() {
    static bool muted = false;
    return muted;
}
} // namespace

void NavTrace::_bind_methods() {
    ClassDB::bind_static_method("NavTrace", D_METHOD("claim"), &NavTrace::claim);
    ClassDB::bind_static_method("NavTrace", D_METHOD("set_muted", "muted"), &NavTrace::set_muted);
    ClassDB::bind_static_method("NavTrace", D_METHOD("is_muted"), &NavTrace::is_muted);

    ClassDB::bind_method(D_METHOD("add_line", "text"), &NavTrace::add_line);
    ClassDB::bind_method(D_METHOD("note_drop", "reason"), &NavTrace::note_drop);
    ClassDB::bind_method(D_METHOD("plan_asked", "job", "role", "from", "to", "expansions",
                                  "max_ms"),
                         &NavTrace::plan_asked);
    ClassDB::bind_method(D_METHOD("plan_answered", "job", "role", "result"),
                         &NavTrace::plan_answered);
    ClassDB::bind_method(D_METHOD("column_map", "at"), &NavTrace::column_map);
    ClassDB::bind_method(D_METHOD("_track_player", "delta"), &NavTrace::track_player,
                         DEFVAL(0.0));

    ClassDB::bind_method(D_METHOD("get_muted"), &NavTrace::get_muted);
    ClassDB::bind_method(D_METHOD("set_muted_property", "muted"),
                         &NavTrace::set_muted_property);
    ClassDB::bind_method(D_METHOD("get_events"), &NavTrace::get_events);
    ClassDB::bind_method(D_METHOD("get_samples"), &NavTrace::get_samples);
    ClassDB::bind_method(D_METHOD("get_player_lines"), &NavTrace::get_player_lines);
    ClassDB::bind_method(D_METHOD("get_drops"), &NavTrace::get_drops);
    ClassDB::bind_method(D_METHOD("get_plans"), &NavTrace::get_plans);
    ClassDB::bind_method(D_METHOD("get_found"), &NavTrace::get_found);
    ClassDB::bind_method(D_METHOD("get_truncated"), &NavTrace::get_truncated);
    ClassDB::bind_method(D_METHOD("get_failed"), &NavTrace::get_failed);

    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "muted"), "set_muted_property", "get_muted");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_events"), "", "get_events");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_samples"), "", "get_samples");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_player_lines"), "", "get_player_lines");
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "drops"), "", "get_drops");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "plans"), "", "get_plans");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "found"), "", "get_found");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "truncated"), "", "get_truncated");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "failed"), "", "get_failed");
}

bool NavTrace::claim() {
    if (claimed_flag()) return false;
    claimed_flag() = true;
    return true;
}

void NavTrace::set_muted(bool muted) {
    muted_flag() = muted;
}

bool NavTrace::is_muted() {
    return muted_flag();
}

void NavTrace::_ready() {
    Time* time = Time::get_singleton();
    start_ms_ = time != nullptr ? time->get_ticks_msec() : 0;
    events_.push_back(String("session ") +
                      (time != nullptr ? time->get_datetime_string_from_system(false, false)
                                       : String("?")));
}

void NavTrace::_process(double delta) {
    track_player(delta);
    next_sample_ -= delta;
    if (next_sample_ > 0.0) return;
    next_sample_ = kSampleSeconds;
    sample();
}

double NavTrace::now() const {
    Time* time = Time::get_singleton();
    const int64_t ticks = time != nullptr ? time->get_ticks_msec() : 0;
    return static_cast<double>(ticks - start_ms_) / 1000.0;
}

void NavTrace::append_line(std::vector<String>& lines, const String& text) {
    lines.push_back(text);
    if (static_cast<int32_t>(lines.size()) > kMaxLines) lines.erase(lines.begin());
}

void NavTrace::add_line(const String& text) {
    append_line(events_, nav_trace::pad_left(nav_trace::fixed(now(), 2), 7) + "s " + text);
}

void NavTrace::note_drop(const String& reason) {
    const int32_t count = drops_.has(reason) ? int32_t(int64_t(drops_[reason])) : 0;
    drops_[reason] = count + 1;
}

void NavTrace::plan_asked(int32_t job, const String& role, const Vector3& from, const Vector3& to,
                          int32_t expansions, double max_ms) {
    ++plans_;
    String line("ASK  ");
    line += nav_trace::pad_right(String::num_int64(job), 4);
    line += " ";
    line += nav_trace::pad_right(role, 8);
    line += " from=";
    line += nav_trace::cell_text(from);
    line += " to=";
    line += nav_trace::cell_text(to);
    line += " budget=";
    line += String::num_int64(expansions);
    line += "exp/";
    line += nav_trace::fixed(max_ms, 0);
    line += "ms";
    add_line(line);
}

void NavTrace::plan_answered(int32_t job, const String& role, const Dictionary& result) {
    const bool did_find = bool(result.get("found", false));
    const bool was_truncated = bool(result.get("truncated", false));
    if (did_find) {
        ++found_;
    } else if (was_truncated) {
        ++truncated_;
    } else {
        ++failed_;
    }
    const PackedVector3Array nodes = result.get("nodes", PackedVector3Array());
    String end = String("none");
    if (!nodes.is_empty()) {
        // The planner hands back SUPPORT cells -- the block under the feet -- so the end of the
        // route is stated as the feet cell standing on it.
        const Vector3 last = nodes[nodes.size() - 1];
        end = nav_trace::cell_text(Vector3(last.x, last.y + 1.0, last.z));
    }
    String line("PLAN ");
    line += nav_trace::pad_right(String::num_int64(job), 4);
    line += " ";
    line += nav_trace::pad_right(role, 8);
    line += " found=";
    line += UtilityFunctions::str(did_find);
    line += " truncated=";
    line += UtilityFunctions::str(was_truncated);
    line += " nodes=";
    line += String::num_int64(nodes.size());
    line += " end=";
    line += end;
    line += " path=";
    line += path_text(nodes);
    line += " ms=";
    line += nav_trace::fixed(double(result.get("ms", 0.0)), 1);
    line += " exp=";
    line += String::num_int64(int64_t(result.get("expansions", 0)));
    line += " error=\"";
    line += String(result.get("error", ""));
    line += "\"";
    add_line(line);
}

String NavTrace::path_text(const PackedVector3Array& nodes) const {
    String out;
    for (int64_t i = 0; i < nodes.size(); ++i) {
        if (i >= kPathCellsShown) {
            out += String(" (+") + String::num_int64(nodes.size() - kPathCellsShown) + ")";
            break;
        }
        if (i > 0) out += String(">");
        const Vector3 cell = nodes[i];
        // Feet cells, like `end`.
        out += nav_trace::cell_text(Vector3(cell.x, cell.y + 1.0, cell.z));
    }
    return out;
}

Array NavTrace::get_events() const {
    Array out;
    for (const String& line : events_) out.push_back(line);
    return out;
}

Array NavTrace::get_samples() const {
    Array out;
    for (const String& line : samples_) out.push_back(line);
    return out;
}

Array NavTrace::get_player_lines() const {
    Array out;
    for (const String& line : player_lines_) out.push_back(line);
    return out;
}

Dictionary NavTrace::get_drops() const {
    return Dictionary(drops_.duplicate());
}
