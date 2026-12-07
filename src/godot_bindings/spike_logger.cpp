#include "godot_bindings/spike_logger.hpp"

#include "godot_bindings/debug_format.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <algorithm>

using namespace godot;

namespace {
constexpr const char* kLogPath = "user://spikes.log";
// Frames the running median is taken over: three seconds at 60, enough that one spike cannot move
// the median it is measured against.
constexpr size_t kWindow = 180;
// A frame is a spike when it is this much over the median AND at least the extra below: a small
// absolute floor keeps a fast machine's 0.3 ms frames from filling the log.
constexpr double kRatio = 1.6;
constexpr double kMinExtraMs = 1.0;
// The median is recomputed every 15th frame from a sorted copy: sorting 180 floats every frame
// would be the logger's own hitch.
constexpr int64_t kMedianEvery = 15;
constexpr size_t kMedianMinSamples = 30;
} // namespace

void SpikeLogger::_bind_methods() {
    ClassDB::bind_method(D_METHOD("summary"), &SpikeLogger::summary);
}

void SpikeLogger::_ready() {
    file_ = FileAccess::open(kLogPath, FileAccess::WRITE);
    start_sec_ = static_cast<double>(Time::get_singleton()->get_ticks_msec()) / 1000.0;
    last_usec_ = Time::get_singleton()->get_ticks_usec();
    last_phys_ = static_cast<int64_t>(Engine::get_singleton()->get_physics_frames());
    SceneTree* const tree = get_tree();
    crowd_ = tree != nullptr ? tree->get_root()->get_node_or_null("Main/MobCrowd") : nullptr;
    if (crowd_ != nullptr) {
        crowd_was_profiling_ = static_cast<bool>(crowd_->get("profiling"));
        crowd_->set("profiling", true);
        last_solves_ = static_cast<int64_t>(crowd_->get("push_solves"));
        last_solve_usec_ = static_cast<int64_t>(crowd_->get("solve_usec"));
    }
    const int32_t goblins = tree != nullptr ? tree->get_nodes_in_group("goblin").size() : 0;
    write_line(debug_fmt("# spike log: threshold %.1fx median and +%.1f ms; goblins: %d", kRatio,
                         kMinExtraMs, goblins));
}

void SpikeLogger::_process(double delta) {
    (void)delta;
    const int64_t now = Time::get_singleton()->get_ticks_usec();
    const double ms = static_cast<double>(now - last_usec_) / 1000.0;
    last_usec_ = now;
    ++frame_;
    const int64_t phys = static_cast<int64_t>(Engine::get_singleton()->get_physics_frames());
    const int64_t phys_steps = phys - last_phys_;
    last_phys_ = phys;
    const double mem =
        Performance::get_singleton()->get_monitor(Performance::MEMORY_STATIC);
    const double objs = Performance::get_singleton()->get_monitor(Performance::OBJECT_COUNT);

    if (times_.size() < kWindow) {
        times_.push_back(static_cast<float>(ms));
    } else {
        times_[static_cast<size_t>(frame_) % kWindow] = static_cast<float>(ms);
    }
    if (frame_ % kMedianEvery == 0 && times_.size() >= kMedianMinSamples) {
        std::vector<float> sorted = times_;
        std::sort(sorted.begin(), sorted.end());
        median_ = sorted[sorted.size() / 2];
    }

    int64_t solves = 0;
    int64_t solve_us = 0;
    if (crowd_ != nullptr) {
        const int64_t s = static_cast<int64_t>(crowd_->get("push_solves"));
        const int64_t u = static_cast<int64_t>(crowd_->get("solve_usec"));
        solves = s - last_solves_;
        solve_us = u - last_solve_usec_;
        last_solves_ = s;
        last_solve_usec_ = u;
    }

    if (median_ > 0.0 && ms > median_ * kRatio && ms - median_ >= kMinExtraMs) {
        const double t =
            static_cast<double>(Time::get_singleton()->get_ticks_msec()) / 1000.0 - start_sec_;
        const double gap = last_spike_sec_ >= 0.0 ? t - last_spike_sec_ : -1.0;
        last_spike_sec_ = t;
        ++spikes_;
        if (gap >= 0.0) {
            gaps_.push_back(gap);
        }
        String line = debug_fmt("t=%.2f gap=%.2f frame=%.2fms (median %.2f) phys=%d solve=%d/%dus", t,
                                gap, ms, median_, static_cast<int32_t>(phys_steps),
                                static_cast<int32_t>(solves), static_cast<int32_t>(solve_us));
        if (crowd_ != nullptr) {
            SceneTree* const tree = get_tree();
            const int32_t awake =
                (tree != nullptr ? tree->get_nodes_in_group("goblin").size() : 0) -
                static_cast<int32_t>(static_cast<int64_t>(crowd_->get("asleep_count")));
            // Bound one at a time: String has no constructor from a Variant, the Variant has the
            // conversion.
            const String tick = crowd_->get("profile_tick_usec");
            const String steer = crowd_->get("profile_steer_usec");
            const String step = crowd_->get("profile_step_usec");
            const String push = crowd_->get("profile_push_usec");
            const String poll = crowd_->get("profile_poll_usec");
            const String hold = crowd_->get("profile_hold_usec");
            const String drain = crowd_->get("profile_drain_usec");
            const String crowd_part =
                String(" cr_tick=") + tick + String(" steer=") + steer + String(" step=") + step +
                String(" push=") + push + String(" poll=") + poll + String(" hold=") + hold +
                String(" drain=") + drain + String(" awake=") + String::num_int64(awake);
            line += crowd_part;
        }
        line += debug_fmt(" proc=%.2fms ph=%.2fms mem=%+.0fKB objs=%+d",
                          Performance::get_singleton()->get_monitor(Performance::TIME_PROCESS) *
                              1000.0,
                          Performance::get_singleton()->get_monitor(
                              Performance::TIME_PHYSICS_PROCESS) *
                              1000.0,
                          (mem - last_mem_) / 1024.0,
                          static_cast<int32_t>(objs - last_objs_));
        write_line(line);
    }
    last_mem_ = mem;
    last_objs_ = objs;
}

void SpikeLogger::write_line(const String& line) {
    if (file_.is_null()) {
        return;
    }
    file_->store_line(line);
    file_->flush();
}

// The summary `/spikes off` shows and appends to the log.
String SpikeLogger::summary() {
    const String path =
        ProjectSettings::get_singleton()->globalize_path(String(kLogPath));
    if (gaps_.empty()) {
        return debug_fmt("%d spike(s), too few for a pattern. Log: %s", spikes_,
                         path.utf8().get_data());
    }
    std::vector<double> sorted = gaps_;
    std::sort(sorted.begin(), sorted.end());
    const String text = debug_fmt("%d spikes; gap min %.2f / median %.2f / max %.2f s. Log: %s",
                                  spikes_, sorted.front(), sorted[sorted.size() / 2],
                                  sorted.back(), path.utf8().get_data());
    write_line(String("# ") + text);
    return text;
}

void SpikeLogger::_exit_tree() {
    if (crowd_ != nullptr) {
        crowd_->set("profiling", crowd_was_profiling_);
    }
    file_ = Ref<FileAccess>();
}
