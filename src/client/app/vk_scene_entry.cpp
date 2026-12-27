// The world-entry frame's breakdown. See vk_scene_session_loop.hpp for the
// watch's state; this file is its sampler and its one printed record.
//
// The roadmap's "one-time frame at world entry" (~105 ms when the world becomes
// visible, about half of it the renderer) needed a per-phase reading, not a
// guess: the watch covers the streamed run's first kEntryWatchFrames iterations
// -- the window the entry frame has to land in -- keeps the worst of them, and
// prints that iteration's wall split into the update half, the CPU work, the
// flush's upload and record phases, the GPU frame and its per-pass timestamps.

#include "src/client/app/vk_scene_session_loop.hpp"

#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_render_device.hpp"
#include "src/client/render/vk_stream.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

// Enough iterations to cover the fill's entry window at any frame rate the
// entry produces, and short enough that a run which never spikes pays only the
// comparisons. At the fill's slowest observed rate this still reaches well past
// the point the world is fully visible.
constexpr int32_t kEntryWatchFrames = 1200;

} // namespace

void GameSession::note_entry_frame() {
    if (entry_printed_ || streamed == nullptr) {
        return;
    }
    if (!entry_watch_) {
        // The watch opens with the streamed world itself: the entry frame is
        // somewhere in the fill's first seconds -- the held mesh drain's release,
        // the first visible pop -- and gating on `settled` would start the window
        // after the frame it exists to find.
        entry_watch_ = true;
    }
    ++entry_frames_;
    const double wall = iter_ms_ > 0.0 ? iter_ms_ : 0.0;
    if (wall <= entry_worst_wall_ms_) {
        if (entry_frames_ >= kEntryWatchFrames) {
            print_entry_frame();
        }
        return;
    }
    entry_worst_wall_ms_ = wall;
    entry_worst_update_ms_ = update_ms_;
    entry_worst_cpu_ms_ = cpu_ms_;
    entry_worst_gpu_ms_ = frame_gpu_ms_;
    entry_worst_surfaces_ = device != nullptr ? device->drawn_surfaces() : 0;
    if (device != nullptr) {
        const FrameGeometry geometry = device->frame_geometry();
        entry_worst_flush_upload_ms_ = geometry.flush_upload_ms;
        entry_worst_flush_record_ms_ = geometry.flush_record_ms;
    }
    entry_worst_passes_ = context != nullptr ? context->last_gpu_passes()
                                             : std::vector<GpuPassTime>{};
    if (entry_frames_ >= kEntryWatchFrames) {
        print_entry_frame();
    }
}

void GameSession::print_entry_frame() {
    entry_printed_ = true;
    if (entry_worst_wall_ms_ <= 0.0) {
        return;
    }
    // `idle` is what the wall has left after the CPU-work measure: the pace
    // sleep and the vsync wait, which a spike frame does not have.
    const double idle_ms = entry_worst_wall_ms_ - entry_worst_cpu_ms_;
    std::printf("[v1] entry-frame: worst of %d entry iterations: %.2f ms wall "
                "(update-half %.2f, cpu-work %.2f, idle %.2f); flush upload %.2f "
                "rec %.2f; gpu %.2f ms; %u surfaces drawn\n",
                entry_frames_, entry_worst_wall_ms_, entry_worst_update_ms_,
                entry_worst_cpu_ms_, idle_ms, entry_worst_flush_upload_ms_,
                entry_worst_flush_record_ms_, entry_worst_gpu_ms_,
                entry_worst_surfaces_);
    if (!entry_worst_passes_.empty()) {
        std::printf("[v1]   gpu passes:");
        for (const GpuPassTime& pass : entry_worst_passes_) {
            std::printf(" %s %.2f", pass.name.c_str(), pass.ms);
        }
        std::printf("\n");
    }
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
