#include "godot_bindings/debug_screen.hpp"

#include "godot_bindings/debug_format.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_set>

using namespace godot;
namespace screen = debug_screen;

// One refresh of every value the machine feeds: the body's position and speed, the OS counters,
// the memory and VRAM gauges. Label::set_text is a no-op on equal text, so a tick that changed
// nothing costs the composition alone.
void DebugScreen::refresh_readout() {
    if (general_body_ == nullptr || performance_body_ == nullptr) {
        return;
    }
    if (open_) {
        ensure_profiling(true);
    }
    String xyz = String("XYZ: -");
    String speed = String("Speed: -");
    if (player_ != nullptr) {
        const Vector3 at = player_->get_global_position();
        xyz = debug_fmt("XYZ: %.3f / %.3f / %.3f", at.x, at.y, at.z);
        speed = speed_line_for(at);
        update_biome(at);
    }
    crowd_line_ = crowd_reading();
    process_line_ = process_reading();
    lights_line_ = lights_reading();
    sleep_line_ = sleep_reading();
    const double step_ms =
        1000.0 / static_cast<double>(std::max(Engine::get_singleton()->get_physics_ticks_per_second(), 1));
    physics_line_ = tick_ms_ < 0.0
                        ? String("  World tick:   -")
                        : debug_fmt("  World tick:   %.3f ms of a %.2f ms step", tick_ms_, step_ms);
    general_body_->set_text(debug_join(PackedStringArray{fps_line_, xyz, speed, clock_line(),
                                                        biome_line_, entities_line(),
                                                        render_line()}));
    memory_line_ = format_memory();
    vram_line_ = format_vram();
    performance_body_->set_text(debug_join(PackedStringArray{
        frame_line_, cpu_time_line_, gpu_time_line_, usage_line(String("CPU"), "get_cpu_usage"),
        usage_line(String("GPU"), "get_gpu_usage"), vram_line_, memory_line_}));
}

// The world's clock as HH:MM, straight from `day_time`: 0 is midnight and 0.5 noon, so the
// fraction is the day's position round 24 h.
String DebugScreen::clock_line() {
    if (chunk_manager_ == nullptr) {
        return String("Time: -");
    }
    const double t = static_cast<double>(chunk_manager_->get("day_time"));
    if (!std::isfinite(t)) {
        return String("Time: -");
    }
    // The nearest minute, wrapped: a day's last second rounds to midnight rather than to 24:00.
    double wrapped = std::fmod(t, 1.0);
    if (wrapped < 0.0) {
        wrapped += 1.0;
    }
    const int32_t minutes =
        static_cast<int32_t>(std::llround(wrapped * 1440.0)) % 1440;
    return debug_fmt("Time: %02d:%02d", minutes / 60, minutes % 60);
}

// The body's speed in blocks per second, from how far it moved since the previous reading over the
// wall clock between the two. Two samples make a reading, so the tick the screen opens on has
// nothing to divide and says so.
String DebugScreen::speed_line_for(const Vector3& at) {
    const int64_t now_usec = Time::get_singleton()->get_ticks_usec();
    const double elapsed = static_cast<double>(now_usec - speed_from_usec_) / 1000000.0;
    const Vector3 from = speed_from_;
    const bool had_sample = speed_measured_;
    speed_from_ = at;
    speed_from_usec_ = now_usec;
    speed_measured_ = true;
    if (!had_sample || elapsed <= 0.0) {
        return String("Speed: -");
    }
    return debug_fmt("Speed: %.2f blocks/s", (at - from).length() / elapsed);
}

// A native percentage, or "-" when the platform has no counter or the binding is not in the loaded
// DLL: an unknown reading must not look like an idle machine.
String DebugScreen::usage_line(const String& prefix, const char* method) {
    if (stats_.is_null()) {
        return prefix + String(": -");
    }
    const double percent = static_cast<double>(stats_->call(method));
    if (percent < 0.0) {
        return prefix + String(": -");
    }
    return debug_fmt("%s: %d%%", prefix.utf8().get_data(),
                     static_cast<int32_t>(std::llround(percent)));
}

// One frame's CPU cost, for the one-second window: the controller's process clock is cumulative,
// so the frames since the last read are the difference over the frames that ran. A clock that went
// backwards has been reset, and that read only seeds the new baseline.
void DebugScreen::sample_frame_costs() {
    // GPU first: the measured value is the last completed frame's, and a renderer without
    // timestamp queries answers 0, which is not a frame that cost nothing.
    if (viewport_rid_.is_valid()) {
        const double gpu_ms = RenderingServer::get_singleton()->viewport_get_measured_render_time_gpu(
            viewport_rid_);
        if (gpu_ms > 0.0) {
            gpu_measured_ms_total_ += gpu_ms;
            ++gpu_measured_samples_;
        }
    }
    if (chunk_manager_ == nullptr || !chunk_manager_->has_method("get_process_clock")) {
        return;
    }
    const Dictionary clock = chunk_manager_->call("get_process_clock");
    const int64_t total_us = static_cast<int64_t>(clock.get("total_us", 0));
    const int64_t count = static_cast<int64_t>(clock.get("count", 0));
    const int64_t frames = count - cpu_count_;
    const int64_t elapsed_us = total_us - cpu_total_us_;
    cpu_total_us_ = total_us;
    cpu_count_ = count;
    const bool seeded = cpu_clock_seeded_;
    cpu_clock_seeded_ = true;
    if (!seeded || frames <= 0 || elapsed_us < 0) {
        return;
    }
    cpu_ms_total_ += (static_cast<double>(elapsed_us) / 1000.0) / static_cast<double>(frames);
    ++cpu_samples_;
}

// Frame rate, frame time, CPU time and the rest of the frame are one picture and are published
// together: a rate averaged over a second beside a cost from the last 50 ms would disagree with
// itself.
void DebugScreen::close_window() {
    const int32_t frames = std::max(frames_, 1);
    const double frame_ms = frame_ms_total_ / static_cast<double>(frames);
    fps_ = static_cast<int32_t>(
        std::llround(static_cast<double>(frames_) / std::max(window_, 0.0001)));
    fps_line_ = debug_fmt("FPS: %d", fps_);
    frame_line_ = debug_fmt("Frame: %.2f ms", frame_ms);
    if (cpu_samples_ > 0) {
        const double cpu_ms = cpu_ms_total_ / static_cast<double>(cpu_samples_);
        cpu_time_line_ = debug_fmt("CPU time: %.3f ms", cpu_ms);
        if (gpu_measured_samples_ > 0) {
            // The engine timed the GPU: it is the card's own work, so a vsynced frame does not
            // report its idle as GPU time.
            gpu_time_line_ = debug_fmt(
                "GPU time: %.3f ms",
                gpu_measured_ms_total_ / static_cast<double>(gpu_measured_samples_));
        } else {
            // Nothing measured it, so the row is the frame less our C++ work -- the GPU plus the
            // script layer, and v-sync's idle wait along with them. The suffix says so.
            gpu_time_line_ = debug_fmt("GPU time: %.3f ms (est)", std::max(frame_ms - cpu_ms, 0.0));
        }
    }
    frames_ = 0;
    window_ = 0.0;
    frame_ms_total_ = 0.0;
    cpu_ms_total_ = 0.0;
    cpu_samples_ = 0;
    gpu_measured_ms_total_ = 0.0;
    gpu_measured_samples_ = 0;
}

// The biome under the body, from the same estimator generation uses. Resampled only when the
// position crosses into another column: one sample is a whole column's climate and lattice work.
void DebugScreen::update_biome(const Vector3& at) {
    if (chunk_manager_ == nullptr || !chunk_manager_->has_method("get_biome_at")) {
        biome_line_ = String("Biome: -");
        return;
    }
    const int32_t x = static_cast<int32_t>(std::floor(at.x));
    const int32_t z = static_cast<int32_t>(std::floor(at.z));
    if (x == biome_x_ && z == biome_z_) {
        return;
    }
    biome_x_ = x;
    biome_z_ = z;
    // Variant has the conversion, String does not take one: bind it before the join.
    const String biome_name = chunk_manager_->call("get_biome_at", x, z);
    biome_line_ = String("Biome: ") + biome_name;
}

String DebugScreen::format_memory() {
    const double used_mb =
        Performance::get_singleton()->get_monitor(Performance::MEMORY_STATIC) / (1024.0 * 1024.0);
    const Dictionary memory = OS::get_singleton()->get_memory_info();
    const double total_mb = static_cast<double>(memory.get("physical", 0)) / (1024.0 * 1024.0);
    if (total_mb <= 0.0) {
        return debug_fmt("Mem: %d MB", static_cast<int32_t>(std::llround(used_mb)));
    }
    return debug_fmt("Mem: %d / %d MB (%d%%)", static_cast<int32_t>(std::llround(used_mb)),
                     static_cast<int32_t>(std::llround(total_mb)),
                     static_cast<int32_t>(std::llround(100.0 * used_mb / total_mb)));
}

// How many entities are alive, counted from the tree rather than from the batch: a batch's
// `used_slots` is the high-water mark of the slots it has drawn and never falls when a body dies.
String DebugScreen::entities_line() {
    SceneTree* const tree = get_tree();
    if (tree == nullptr) {
        return String("Entities: -");
    }
    std::unordered_set<int64_t> seen;
    for (const char* group : screen::kEntityGroups) {
        const Array nodes = tree->get_nodes_in_group(StringName(group));
        for (int64_t i = 0; i < nodes.size(); ++i) {
            Node* const node = Object::cast_to<Node>(nodes[i]);
            if (node != nullptr) {
                seen.insert(node->get_instance_id());
            }
        }
    }
    return debug_fmt("Entities: %d", static_cast<int32_t>(seen.size()));
}

// The streaming radius in the units it is set in (`ChunkManager.render_distance`, chunks) and in
// the blocks it covers, which is the scale the coordinates beside it are in.
String DebugScreen::render_line() {
    if (chunk_manager_ == nullptr) {
        return String("RD: -");
    }
    const int32_t chunks = static_cast<int32_t>(chunk_manager_->get("render_distance"));
    if (chunks <= 0) {
        return String("RD: -");
    }
    int32_t width = 32;
    if (chunk_manager_->has_method("get_chunk_size")) {
        width = static_cast<int32_t>(chunk_manager_->call("get_chunk_size"));
    }
    return debug_fmt("RD: %d chunks (%d blocks)", chunks, chunks * width);
}

// What the engine has on the card against what the card has, in MB and as its share of the card
// (the MEASURED allocation rather than a limit, so it can pass 100% when Godot spills into shared
// memory). The total comes from the native sampler because Godot has no capacity monitor.
String DebugScreen::format_vram() {
    const double used_mb = Performance::get_singleton()->get_monitor(
                               Performance::RENDER_VIDEO_MEM_USED) /
                           (1024.0 * 1024.0);
    double total_mb = -1.0;
    if (!stats_.is_null()) {
        total_mb = static_cast<double>(stats_->call("get_vram_total"));
    }
    return vram_reading(used_mb, total_mb);
}

// The row from the two figures alone, so a probe can pin the format: "-" when nothing is allocated
// (the headless renderer keeps no video memory, which is nothing to measure rather than a card
// with nothing on it), the used figure alone when there is no capacity to compare it against, and
// otherwise the use as a share of the card beside it.
String DebugScreen::vram_reading(double used_mb, double total_mb) const {
    if (used_mb <= 0.0) {
        return String("VRAM: -");
    }
    if (total_mb <= 0.0) {
        return debug_fmt("VRAM: %d MB", static_cast<int32_t>(std::llround(used_mb)));
    }
    return debug_fmt("VRAM: %d / %d MB (%d%%)", static_cast<int32_t>(std::llround(used_mb)),
                     static_cast<int32_t>(std::llround(total_mb)),
                     static_cast<int32_t>(std::llround(100.0 * used_mb / total_mb)));
}
