#include "godot_bindings/debug_tick_marker.hpp"

#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

namespace {
// The script's own two numbers: far enough either side of every other physics callback that
// nothing a game node does sits outside the bracket.
constexpr int32_t kStartPriority = -2000;
constexpr int32_t kEndPriority = 2000;
} // namespace

void DebugTickMarker::_bind_methods() {
    ClassDB::bind_method(D_METHOD("set_is_end", "value"), &DebugTickMarker::set_is_end);
    ClassDB::bind_method(D_METHOD("get_start_us"), &DebugTickMarker::get_start_us);
    ClassDB::bind_method(D_METHOD("get_total_us"), &DebugTickMarker::get_total_us);
    ClassDB::bind_method(D_METHOD("get_ticks"), &DebugTickMarker::get_ticks);
    ClassDB::bind_method(D_METHOD("reset_totals"), &DebugTickMarker::reset_totals);
}

void DebugTickMarker::_ready() {
    set_physics_process_priority(is_end_ ? kEndPriority : kStartPriority);
}

void DebugTickMarker::_physics_process(double delta) {
    (void)delta;
    const int64_t now = Time::get_singleton()->get_ticks_usec();
    if (!is_end_) {
        start_us_ = now;
        return;
    }
    if (clock_ != nullptr && clock_->get_start_us() > 0) {
        total_us_ += now - clock_->get_start_us();
        ++ticks_;
    }
}
