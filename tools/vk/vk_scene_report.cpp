// The run's report lines: see vk_scene_report.hpp. The bodies are the ones vk_scene.cpp
// carried, unchanged.

#include "tools/vk/vk_scene_report.hpp"

#include "core/inventory.hpp"
#include "core/shard_lock.hpp"
#include "tools/vk/vk_stream.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

const char* present_mode_name(VkPresentModeKHR mode) {
    switch (mode) {
        case VK_PRESENT_MODE_IMMEDIATE_KHR: return "immediate";
        case VK_PRESENT_MODE_MAILBOX_KHR: return "mailbox";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "fifo-relaxed";
        default: return "fifo";
    }
}

void print_stats(const char* label, const FrameStats& stats, const SceneBounds& bounds) {
    std::printf("[v1] %s %u frames: %.2f ms avg, %.2f ms worst, gpu %.2f ms avg, gpu %.2f ms "
                "worst; %d columns, %d chunks, %d surfaces, %u draw calls, %u vertices, "
                "%u triangles\n",
                label, stats.frames, stats.average(), stats.worst_ms, stats.gpu_average(),
                stats.gpu_worst_ms, bounds.columns, bounds.chunks, bounds.surfaces, stats.draws,
                stats.vertices, stats.triangles);
    // The hitch line, separate from the one above so an existing reader of the `ran`
    // line keeps parsing what it always did. Percentages as well as counts, because
    // 3 frames out of 300 and 3 out of 30,000 are different builds.
    const double over_60 = stats.frames > 0
                               ? 100.0 * static_cast<double>(stats.over_60hz) /
                                     static_cast<double>(stats.frames)
                               : 0.0;
    const double over_30 = stats.frames > 0
                               ? 100.0 * static_cast<double>(stats.over_30hz) /
                                     static_cast<double>(stats.frames)
                               : 0.0;
    std::printf("[v1] hitches: %u of %u frames over 16.7 ms (%.1f%%), %u over 33.3 ms (%.1f%%), "
                "worst %.2f ms\n",
                stats.over_60hz, stats.frames, over_60, stats.over_30hz, over_30, stats.worst_ms);
    // What the frustum test did with the chunk surfaces this frame: how many it looked
    // at and how many it skipped. A separate line rather than new fields on `ran`, so an
    // existing reader of that line keeps parsing it.
    if (stats.tested > 0) {
        const double culled_pct =
            100.0 * static_cast<double>(stats.culled) / static_cast<double>(stats.tested);
        std::printf("[v1] cull: %u of %u chunk surfaces culled (%.1f%%), %u drawn\n",
                    stats.culled, stats.tested, culled_pct, stats.draws);
    }
    // A mesh with no box is drawn unconditionally: it is never tested, so it is not in
    // the percentage above. Printed only when there are some -- the line exists to say
    // what the ratio does not cover, not to add a zero to every run.
    if (stats.unbounded > 0) {
        std::printf("[v1] no-bounds: %u chunk surfaces drawn without a cull test\n",
                    stats.unbounded);
    }
    // The other half of the shard telemetry: how long the exclusive sections were
    // HELD, split by the work that held them. A reader's wait is one view of the same
    // contention; if the holds come back short while readers waited milliseconds, the
    // section is not the problem and the wait is queueing or scheduling instead.
    {
        uint64_t holds[3 * VoxelEngine::shard_writer::kKindCount];
        VoxelEngine::shard_hold::drain(holds);
        char line[320];
        VoxelEngine::shard_hold::format(holds, line, sizeof(line));
        std::printf("[v1] %s\n", line);
    }
    std::fflush(stdout);
}

void print_run_tail(StreamedWorld* streamed, VoxelEngine::Inventory& inventory,
                    const Options& options, const Camera& camera, float flew_start_x,
                    uint32_t flew_frames, uint32_t measured_frames) {
    if (streamed != nullptr) {
        streamed->save_state(inventory);
        streamed->print_summary();
        if (options.find_water) streamed->print_water();
        if (options.block_at[0] >= 0) {
            streamed->print_block(options.block_at[0], options.block_at[1],
                                  options.block_at[2]);
        }
    }
    if (options.fly) {
        print_flight_summary(camera, flew_start_x, flew_frames, measured_frames,
                             kFlyBlocksPerSecond);
    }
}

} // namespace detail
} // namespace vk1
