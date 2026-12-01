#include "godot_bindings/nav_route_cache.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace godot;

namespace {

// How long a finished plan is kept, in physics frames: two seconds. A live body collects its plan on
// its next tick, so anything older than this has no owner left.
constexpr int64_t kPlanMaxAgeFrames = 120;
// A hard bound, so a session that leaks plans cannot grow the table without end. When it is reached
// the OLDEST entries go first.
constexpr size_t kMaxFinished = 512;

// One finished plan, in the planner's own units. Std types only: this lives in a function-local
// static, and a godot-cpp object there would be constructed before the extension's interface table
// exists (AGENTS.md) and destroyed after it is gone.
struct PlanRecord {
    int64_t id = 0;
    bool found = false;
    bool truncated = false;
    bool budget_exhausted = false;
    bool time_exhausted = false;
    double ms = 0.0;
    int64_t expansions = 0;
    int64_t columns = 0;
    int64_t cells = 0;
    int64_t locks = 0;
    std::string error;
    std::vector<Vector3> nodes;
    std::vector<Vector3> waypoints;
    int64_t arrived_frame = 0;
};

std::unordered_map<int64_t, PlanRecord>& table() {
    static std::unordered_map<int64_t, PlanRecord> finished;
    return finished;
}

// The physics frame the table was last filled on.
int64_t& drained_frame() {
    static int64_t frame = -1;
    return frame;
}

// The planner answers with a PackedVector3Array, but a stub or a future binding may answer with a
// plain Array of Vector3 -- the script's `var cells: PackedVector3Array = result.get(...)` converts
// either, so this has to as well or a found plan quietly becomes an empty route.
std::vector<Vector3> to_cells(const Variant& value) {
    std::vector<Vector3> out;
    if (value.get_type() == Variant::PACKED_VECTOR3_ARRAY) {
        const PackedVector3Array cells = value;
        out.reserve(static_cast<size_t>(cells.size()));
        for (int64_t i = 0; i < cells.size(); ++i) out.push_back(cells[i]);
        return out;
    }
    if (value.get_type() == Variant::ARRAY) {
        const Array cells = value;
        out.reserve(static_cast<size_t>(cells.size()));
        for (int64_t i = 0; i < cells.size(); ++i) {
            if (cells[i].get_type() == Variant::VECTOR3) out.push_back(cells[i]);
        }
    }
    return out;
}

PackedVector3Array to_packed(const std::vector<Vector3>& cells) {
    PackedVector3Array out;
    out.resize(static_cast<int64_t>(cells.size()));
    for (size_t i = 0; i < cells.size(); ++i) out.set(static_cast<int64_t>(i), cells[i]);
    return out;
}

void expire(int64_t frame) {
    auto& finished = table();
    for (auto it = finished.begin(); it != finished.end();) {
        if (frame - it->second.arrived_frame > kPlanMaxAgeFrames) {
            it = finished.erase(it);
        } else {
            ++it;
        }
    }
    while (finished.size() > kMaxFinished) {
        auto oldest = finished.begin();
        for (auto it = finished.begin(); it != finished.end(); ++it) {
            if (it->second.arrived_frame < oldest->second.arrived_frame) oldest = it;
        }
        finished.erase(oldest);
    }
}

} // namespace

void NavRouteCache::_bind_methods() {
    ClassDB::bind_static_method(get_class_static(), D_METHOD("poll", "chunk_manager"),
                                &NavRouteCache::poll);
    ClassDB::bind_static_method(get_class_static(), D_METHOD("take", "job"), &NavRouteCache::take);
}

void NavRouteCache::poll(Node* chunk_manager) {
    if (chunk_manager == nullptr) return;
    const int64_t frame = static_cast<int64_t>(Engine::get_singleton()->get_physics_frames());
    if (frame == drained_frame()) return;
    drained_frame() = frame;
    const Array plans = chunk_manager->call("poll_paths");
    for (int64_t i = 0; i < plans.size(); ++i) {
        if (plans[i].get_type() != Variant::DICTIONARY) continue;
        const Dictionary entry = plans[i];
        const int64_t id = static_cast<int64_t>(entry.get("id", 0));
        if (id == 0) continue;
        PlanRecord record;
        record.id = id;
        record.found = static_cast<bool>(entry.get("found", false));
        record.truncated = static_cast<bool>(entry.get("truncated", false));
        record.budget_exhausted = static_cast<bool>(entry.get("budget_exhausted", false));
        record.time_exhausted = static_cast<bool>(entry.get("time_exhausted", false));
        record.ms = static_cast<double>(entry.get("ms", 0.0));
        record.expansions = static_cast<int64_t>(entry.get("expansions", 0));
        record.columns = static_cast<int64_t>(entry.get("columns", 0));
        record.cells = static_cast<int64_t>(entry.get("cells", 0));
        record.locks = static_cast<int64_t>(entry.get("locks", 0));
        const String error = entry.get("error", String());
        record.error = std::string(error.utf8().get_data());
        record.nodes = to_cells(entry.get("nodes", Variant()));
        record.waypoints = to_cells(entry.get("waypoints", Variant()));
        record.arrived_frame = frame;
        table()[id] = std::move(record);
    }
    expire(frame);
}

Dictionary NavRouteCache::take(int32_t job) {
    if (job == 0) return Dictionary();
    auto& finished = table();
    const auto found = finished.find(job);
    if (found == finished.end()) return Dictionary();
    const PlanRecord record = std::move(found->second);
    finished.erase(found);
    Dictionary entry;
    entry["id"] = record.id;
    entry["found"] = record.found;
    entry["truncated"] = record.truncated;
    entry["budget_exhausted"] = record.budget_exhausted;
    entry["time_exhausted"] = record.time_exhausted;
    entry["error"] = String(record.error.c_str());
    entry["ms"] = record.ms;
    entry["expansions"] = record.expansions;
    entry["columns"] = record.columns;
    entry["cells"] = record.cells;
    entry["locks"] = record.locks;
    entry["nodes"] = to_packed(record.nodes);
    entry["waypoints"] = to_packed(record.waypoints);
    return entry;
}
