#include "godot_bindings/goblin.hpp"

#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/goblin_config.hpp"
#include "godot_bindings/goblin_internal.hpp"

using namespace godot;
using namespace goblin_cfg;

// Asking for a route, and claiming the answer.
//
// The planner is the engine's own ground planner, on a worker: `request_path` queues a job and hands
// back its id, and the finished answer is claimed by id through the shared table in
// nav_route_cache.cpp. A route is a list of SUPPORT cells -- the block a body stands on, one under
// its feet -- and everything here treats them that way.

// Ask the planner for a route to `target` and walk it when it arrives. Public so a probe (or a
// later "go there" call) drives the same path the idle timer does.
int32_t Goblin::walk_to(const Vector3& target, int32_t expansions, double max_ms) {
    // The destination is remembered even when the ask is refused, so a route that has to be
    // re-planned later knows where it was going.
    goal_ = target;
    // A plan of this body's own replaces whatever the shared field was walking: the two route
    // sources do not mix.
    flowing_ = false;
    if (chunk_node_ == nullptr || !sim_.valid() || job_ != 0) return 0;
    // The planner re-anchors both ends onto their column's surface, so a target is a column to stand
    // in; its height is a hint, not a demand -- WHICH IS WHY THE START HAS TO BE THE CELL THE BODY
    // STANDS ON. At the edge of a lip the body's centre is over the hole and it is carried by the
    // cells its box overlaps; asking from that hole column anchors the start on the pit floor.
    const Vector3 from = _standing_cell(tick_feet());
    planned_from_ = from;
    // The route is for THIS body's box, not a player's: a goblin fits under what a player does not.
    // The typed pointer is the fast path; a stub world is a Node with its own `request_path`.
    job_ = chunks_ != nullptr
        ? static_cast<int32_t>(chunks_->request_path(from, target, expansions, max_ms,
                                                     static_cast<float>(body_height_)))
        : static_cast<int32_t>(chunk_node_->call("request_path", from, target, expansions, max_ms,
                                                 static_cast<float>(body_height_)));
    job_tick_ = static_cast<int32_t>(sim_.get_tick_count());
    planned_goal_ = target;
    goal_expansions_ = expansions;
    goal_max_ms_ = max_ms;
    plan_role_ = speed_state_;
    trace_plan_asked(job_, from, target, expansions, max_ms);
    if (job_ == 0) {
        // Nothing was asked (the planner is busy or refused): hold off a moment rather than rolling
        // again on the next tick.
        idle_ticks_ = kFailedRetryTicks;
    }
    return job_;
}

// The crowd's shared field, if the world has one and it can answer from where this body stands.
//
// A segment goes through the SAME bookkeeping a plan does, so the head-skip, the refused-rise rule
// and `planned_goal_` all apply; what it skips is the trace's per-plan lines and the chase's budget
// ladder. False is the whole fallback contract: no crowd field yet, a target outside its reach, or
// the body standing on a cell the field does not hold. The caller then asks its own search.
bool Goblin::flow_route(const Vector3& target) {
    if (chunk_node_ == nullptr || !sim_.valid() || job_ != 0) return false;
    const PackedVector3Array cells = chunks_ != nullptr
        ? chunks_->flow_route(target, tick_feet(), kFlowSegmentCells,
                              static_cast<float>(body_height_))
        : PackedVector3Array(chunk_node_->call("flow_route", target, tick_feet(),
                                               kFlowSegmentCells,
                                               static_cast<float>(body_height_)));
    if (cells.is_empty()) return false;
    goal_ = target;
    planned_goal_ = target;
    planned_from_ = goblin::inf();
    Dictionary result;
    result["found"] = true;
    result["truncated"] = false;
    result["nodes"] = cells;
    _take_route(result, "flow");
    if (route_.empty()) {
        // The head-skip or the rise refusal threw the segment away: that is "not answerable" for
        // this body, so the caller falls through to its own plan rather than re-asking forever.
        flowing_ = false;
        return false;
    }
    flowing_ = true;
    return true;
}

// A plan that never came back is not an answer the body can wait on: `job_` gates every re-ask. The
// job is forgotten and a new plan is owed; the ask itself happens on the normal clocks, so a lost
// answer costs a little standing, not a freeze.
void Goblin::expire_plan(int32_t now) {
    if (job_ == 0) return;
    if (now - job_tick_ <= kPlanTimeoutTicks) return;
    trace_say(String("PLAN lost after ") + String::num_int64(now - job_tick_) + " ticks (job=" +
              String::num_int64(job_) + ")");
    job_ = 0;
    replan_reason_ = "the plan never came back";
    needs_replan_ = true;
}

// The plan is back. What is walked is the planner's own cells, not the smoothed waypoints: the
// smoother pulls a route into long straight legs, and a leg is walked as a straight line -- which is
// how a goblin stepped off ledges and waded through what the plan had gone round.
void Goblin::_take_route(const Dictionary& result, const String& source) {
    if (source == "plan") {
        flowing_ = false;
        trace_plan_answered(job_, result);
    }
    // A cut-off answer is a reason to ask again with more to spend, and a whole one to stop paying
    // for it. An answer with NOTHING in it counts with the cut-off ones. Only a plan this body ASKED
    // for moves the chase's budget: a flow segment is found by construction.
    if (enemy() != nullptr && source == "plan") {
        if (static_cast<bool>(result.get("found", false)) &&
            !static_cast<bool>(result.get("truncated", false))) {
            chase_ms_ = kChaseMaxMs;
        } else {
            chase_ms_ = std::min(chase_ms_ * 2.0, kChaseBudgetLimitMs);
        }
    }
    runup_ticks_ = 0;
    job_ = 0;
    route_.clear();
    next_ = 0;
    // A cut-off answer for a STROLL is not walked at all: the point the roll aimed at is
    // `STROLL_UP` above the feet, which in a pit is the hillside. The first cut-off re-aims the roll
    // at the body's OWN level; the second gives the goal up and stands.
    if (static_cast<bool>(result.get("truncated", false)) && enemy() == nullptr &&
        plan_role_ == "idle") {
        if (!stroll_reaimed_) {
            reaim_stroll();
            return;
        }
        replan_reason_ = "the cut-off answer survived the re-aim";
        trace_route_dropped();
        goal_ = Vector3(0, 0, 0);
        planned_goal_ = Vector3(0, 0, 0);
        planned_from_ = goblin::inf();
        needs_replan_ = false;
        idle_ticks_ = kFailedRetryTicks;
        return;
    }
    PackedVector3Array cells = result.get("nodes", PackedVector3Array());
    if (cells.is_empty()) cells = result.get("waypoints", PackedVector3Array());
    const Vector3 feet = tick_feet();
    const int32_t own_x = goblin::floori(feet.x);
    const int32_t own_z = goblin::floori(feet.z);
    // The cells already stood in are skipped by COLUMN, not by a radius to their middles: the
    // radius was wide enough to cover the NEXT cell when the body stood near the edge of its own,
    // and a route that begins two columns off is read as a HOP across a gap.
    const Vector3 stand = !goblin::is_inf(planned_from_) ? planned_from_ : _standing_cell(feet);
    const int32_t stand_x = goblin::floori(stand.x);
    const int32_t stand_z = goblin::floori(stand.z);
    for (int64_t i = 0; i < cells.size(); ++i) {
        const Vector3 cell = cells[i];
        if (route_.empty() &&
            ((goblin::floori(cell.x) == own_x && goblin::floori(cell.z) == own_z) ||
             (goblin::floori(cell.x) == stand_x && goblin::floori(cell.z) == stand_z))) {
            continue;
        }
        route_.push_back(cell);
    }
    // A route that OPENS with a rise this body has already failed to climb is the same answer to the
    // same question, so it is dropped rather than pressed at again. The refusal expires, so a world
    // that changed under it is not refused forever.
    if (!route_.empty() && route_[0] == refused_head_ &&
        sim_.get_tick_count() < refused_until_) {
        replan_reason_ = "the same rise came back";
        trace_route_dropped();
        route_.clear();
        next_ = 0;
        idle_ticks_ = kFailedRetryTicks;
        return;
    }
    // A route that goes NOWHERE is not a stroll: look again soon rather than standing for the whole
    // idle wait on a column that turned out to be unreachable.
    if (route_.empty()) {
        route_.clear();
        idle_ticks_ = kFailedRetryTicks;
        return;
    }
    closest_ = kInf;
    stuck_ticks_ = 0;
}

int32_t Goblin::chase_expansion_cap() const {
    return static_cast<int32_t>(kChaseExpansions * (chase_ms_ / kChaseMaxMs));
}

// The yaw of the point it is looking at, which is the direction its head wants to face.
double Goblin::look_yaw() const {
    const Vector3 to = look_point_ - tick_feet();
    return std::atan2(static_cast<double>(-to.x), static_cast<double>(-to.z));
}

// Point the head at a world point (and remember that it is looking at one).
void Goblin::_set_look(const Vector3& point) {
    look_point_ = point;
    looking_ = true;
    Node3D* m = model();
    if (m != nullptr && m->has_method("look_at_point")) m->call("look_at_point", look_point_);
}

// Straight ahead again: the head eases there, so this only has to stop asking for a point.
void Goblin::_clear_look() {
    if (!looking_) return;
    looking_ = false;
    Node3D* m = model();
    if (m != nullptr && m->has_method("clear_look")) m->call("clear_look");
}
