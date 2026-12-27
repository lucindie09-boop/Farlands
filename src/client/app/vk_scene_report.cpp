// The run's report lines: see vk_scene_report.hpp. The bodies are the ones vk_scene.cpp
// carried, unchanged.

#include "src/client/app/vk_scene_report.hpp"

#include "src/client/ui/vk_chat_world.hpp"
#include "src/client/render/vk_context.hpp"

#include "core/inventory.hpp"
#include "core/platform.hpp"
#include "core/shard_lock.hpp"
#include "src/client/platform/vk_monitor.hpp"
#include "src/client/render/vk_stream.hpp"
#include "ui/debug_report_page.hpp"
#include "ui/spike_log.hpp"

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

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

void print_stats(const char* label, const FrameStats& stats, const SceneBounds& bounds,
                 bool with_report, const Context* context) {
    std::printf("[v1] %s %u frames: %.2f ms avg, %.2f ms worst, gpu %.2f ms avg, gpu %.2f ms "
                "worst; %d columns, %d chunks, %d surfaces, %u draw calls, %u vertices, "
                "%u triangles\n",
                label, stats.frames, stats.average(), stats.worst_ms, stats.gpu_average(),
                stats.gpu_worst_ms, bounds.columns, bounds.chunks, bounds.surfaces, stats.draws,
                stats.vertices, stats.triangles);
    // The device's own memory picture: what this process holds on the
    // device-local heaps against the driver's budget for them. On a small
    // card the budget is the number a streaming run has to fit inside, and a
    // slab that cannot allocate drops surfaces -- so the reading is printed
    // whenever the device can answer it, every second and at the end.
    if (context != nullptr) {
        double vram_used_mb = -1.0;
        double vram_budget_mb = -1.0;
        if (context->device_memory_budget_mb(vram_used_mb, vram_budget_mb)) {
            std::printf("[v1] vram: %.0f / %.0f MB\n", vram_used_mb, vram_budget_mb);
        }
    }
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
    // Hitches per wall second as well as per frame: at a thousand-fps settled
    // frame "5 of 912" is one stutter every ~0.2 s, which the percentage hides.
    const double wall_seconds = stats.wall_ms / 1000.0;
    const double hitches_per_second =
        wall_seconds > 0.0 ? static_cast<double>(stats.over_60hz) / wall_seconds : 0.0;
    std::printf("[v1] hitches: %u of %u frames over 16.7 ms (%.1f%%, %.2f/s), %u over 33.3 ms "
                "(%.1f%%), worst %.2f ms; wall p95 %.2f ms, p99 %.2f ms, worst-1%% avg %.2f ms; "
                "gpu p95 %.2f ms, p99 %.2f ms\n",
                stats.over_60hz, stats.frames, over_60, hitches_per_second, stats.over_30hz,
                over_30, stats.worst_ms, stats.wall_p95(), stats.wall_p99(),
                stats.worst_1pct_avg_ms(), stats.gpu_p95(), stats.gpu_p99());
    // Each render pass's share of the GPU frame: scene, then any post-chain pass in its order,
    // then the present pass (composite and HUD). A pass that did not run is absent rather than
    // printed as zero, and a device without timestamp queries has no line at all.
    if (!stats.pass_stats.empty()) {
        std::printf("[v1] gpu passes:");
        for (const FrameStats::GpuPassStat& pass : stats.pass_stats) {
            std::printf(" %s %.2f avg/%.2f worst;", pass.name.c_str(), pass.average(),
                        pass.worst_ms);
        }
        std::printf("\n");
    }
    // What the frustum test did with the chunk surfaces this frame: how many it looked
    // at and how many it skipped. A separate line rather than new fields on `ran`, so an
    // existing reader of that line keeps parsing it.
    if (stats.tested > 0) {
        const double culled_pct =
            100.0 * static_cast<double>(stats.culled) / static_cast<double>(stats.tested);
        std::printf("[v1] cull: %u of %u chunk surfaces culled (%.1f%%), %u drawn\n",
                    stats.culled, stats.tested, culled_pct, stats.draws);
    }
    // Hi-Z occlusion's own numbers: how many drawables the pyramid tested and
    // how many surfaces the walk skipped on its verdict -- the occluded share
    // of the frame the "cull" line's frustum count cannot see.
    if (stats.hiz_entries > 0) {
        std::printf("[v1] hiz: %u run entries tested, %u runs occlusion-culled\n",
                    stats.hiz_entries, stats.hiz_culled);
    }
    // A mesh with no box is drawn unconditionally: it is never tested, so it is not in
    // the percentage above. Printed only when there are some -- the line exists to say
    // what the ratio does not cover, not to add a zero to every run.
    if (stats.unbounded > 0) {
        std::printf("[v1] no-bounds: %u chunk surfaces drawn without a cull test\n",
                    stats.unbounded);
    }
    // The device flush's own CPU cost, split: the upload drain and the cull+emit
    // record walk. The wall-minus-GPU gap a streaming frame shows lives in this
    // pair, so it gets its own line like the cull counters do.
    if (stats.frames > 0 && (stats.flush_upload_ms > 0.0 || stats.flush_record_ms > 0.0)) {
        const double frames = static_cast<double>(stats.frames);
        std::printf("[v1] flush cpu: %.2f ms avg upload, %.2f ms avg cull+emit\n",
                    stats.flush_upload_ms / frames, stats.flush_record_ms / frames);
        if (stats.walk_ms > 0.0) {
            std::printf("[v1]   walk %.2f ms, merge+emit+water %.2f ms\n",
                        stats.walk_ms / frames,
                        (stats.flush_record_ms - stats.walk_ms) / frames);
        }
        uint64_t prof_total = 0;
        for (uint32_t p = 0; p < 6; ++p) {
            prof_total += stats.walk_prof[p];
        }
        if (prof_total > 0) {
            // The five named phases cover surviving drawables end to end;
            // skipped (dead/invisible) slots cost loop overhead only and are
            // not in the ticks.
            static const char* kNames[6] = {"fetch+mesh", "box+frustum", "hiz",
                                            "facing+dist", "plan-culled",
                                            "plan-emit"};
            std::printf("[v1]   walk phases:");
            for (uint32_t p = 0; p < 6; ++p) {
                std::printf(" %s %.0f%%", kNames[p],
                            100.0 * static_cast<double>(stats.walk_prof[p]) /
                                static_cast<double>(prof_total));
            }
            std::printf("\n");
        }
    }
    // Draws the indirect path refused: surfaces past the slab array's capacity
    // and commands past a region's ceiling. Either means the frame drew less
    // than the world contains, so the count is printed whenever it is non-zero.
    if (stats.integrity_skipped > 0 || stats.integrity_dropped > 0) {
        std::printf("[v1] dropped: %llu surfaces past the slab limit, %llu commands "
                    "past capacity\n",
                    static_cast<unsigned long long>(stats.integrity_skipped),
                    static_cast<unsigned long long>(stats.integrity_dropped));
    }
    // The drawn triangles' distance histogram: the LOD question is how much of the
    // frame's geometry sits far enough out that a coarser tier could carry it.
    uint64_t dist_total = 0;
    for (uint64_t tris : stats.dist_tris) {
        dist_total += tris;
    }
    if (dist_total > 0) {
        std::printf("[v1] tris by dist:");
        for (uint32_t i = 0; i < 6; ++i) {
            if (i == 5) {
                std::printf(" >=1280:%llu", static_cast<unsigned long long>(stats.dist_tris[i]));
            } else {
                std::printf(" %u-%u:%llu", i * 256, i * 256 + 255,
                            static_cast<unsigned long long>(stats.dist_tris[i]));
            }
        }
        std::printf("\n");
    }
    // `--face-cull`'s histogram: drawn triangles per cardinal facing, the share
    // the camera mask would have removed, and the commands the split emitted --
    // the three numbers that say whether the cull paid for its extra draws.
    uint64_t facing_total = 0;
    for (uint64_t tris : stats.facing_tris) {
        facing_total += tris;
    }
    if (facing_total > 0) {
        const double culled_pct = 100.0 * static_cast<double>(stats.facing_culled) /
                                  static_cast<double>(facing_total + stats.facing_culled);
        std::printf("[v1] tris by facing: +x:%llu -x:%llu +y:%llu -y:%llu +z:%llu -z:%llu "
                    "other:%llu | face-cull est: %llu tris (%.1f%%) | %llu cmds\n",
                    static_cast<unsigned long long>(stats.facing_tris[0]),
                    static_cast<unsigned long long>(stats.facing_tris[1]),
                    static_cast<unsigned long long>(stats.facing_tris[2]),
                    static_cast<unsigned long long>(stats.facing_tris[3]),
                    static_cast<unsigned long long>(stats.facing_tris[4]),
                    static_cast<unsigned long long>(stats.facing_tris[5]),
                    static_cast<unsigned long long>(stats.facing_tris[6]),
                    static_cast<unsigned long long>(stats.facing_culled), culled_pct,
                    static_cast<unsigned long long>(stats.facing_commands));
    }
    // `--occlusion`: draws whose every sample failed the depth test are the geometry
    // a Hi-Z cull would remove, weighted by the triangles they carried.
    if (stats.occ_draws > 0) {
        const double occluded_pct = 100.0 * static_cast<double>(stats.occ_occluded_tris) /
                                    static_cast<double>(stats.occ_tris > 0 ? stats.occ_tris : 1);
        std::printf("[v1] occlusion: %llu of %llu draws produced no samples (%llu tris, "
                    "%.1f%% of %llu)\n",
                    static_cast<unsigned long long>(stats.occ_occluded_draws),
                    static_cast<unsigned long long>(stats.occ_draws),
                    static_cast<unsigned long long>(stats.occ_occluded_tris), occluded_pct,
                    static_cast<unsigned long long>(stats.occ_tris));
        // The breakdown the Hi-Z granularity question needs: which facing runs
        // and which distance bands the zero-sample draws concentrate in. Each
        // line is occluded/total tris and the share.
        static const char* kFacingNames[8] = {"+x", "-x", "+y", "-y",
                                              "+z", "-z", "other", "whole"};
        std::printf("[v1] occ by facing:");
        for (uint32_t f = 0; f < 8; ++f) {
            const uint64_t total = stats.occ_facing[f][0];
            if (total == 0) {
                continue;
            }
            std::printf(" %s:%llu/%llu(%.0f%%)", kFacingNames[f],
                        static_cast<unsigned long long>(stats.occ_facing[f][1]),
                        static_cast<unsigned long long>(total),
                        100.0 * static_cast<double>(stats.occ_facing[f][1])
                            / static_cast<double>(total));
        }
        std::printf("\n[v1] occ by dist:");
        for (uint32_t d = 0; d < 6; ++d) {
            const uint64_t total = stats.occ_dist[d][0];
            if (total == 0) {
                continue;
            }
            std::printf(" <%u:%llu/%llu(%.0f%%)", d * 256,
                        static_cast<unsigned long long>(stats.occ_dist[d][1]),
                        static_cast<unsigned long long>(total),
                        100.0 * static_cast<double>(stats.occ_dist[d][1])
                            / static_cast<double>(total));
        }
        std::printf("\n");
    }
    // The seconds line stops here: the P page's block below waits 100 ms between two reads of
    // the process's CPU share, and that wait is a stutter on the frame it lands in. It is the end
    // of the run's block only, which is what `with_report` says.
    if (!with_report) {
        std::fflush(stdout);
        return;
    }
    // The P page's block: the same numbers in the page's own row order, so a run's log can be
    // read the way the screen reads. The fill phase is the streamer's, the lock row the session's
    // own tally, and `Proc` and `Mem` this process's, read from the platform.
    {
        farlands::ui::debug_report::Readings report;
        report.frame_ms = stats.average();
        report.gpu_ms = stats.gpu_average();
        report.draws = static_cast<int32_t>(stats.draws);
        report.surfaces = bounds.surfaces;
        report.chunks = bounds.chunks;
        report.fill_ms = -1.0;
        report.mesh_ms = -1.0;
        report.objects = static_cast<int32_t>(stats.draws);
        // The process's own CPU share and working set. The share is a change between two reads
        // and this block runs once, at the end of a run, so the interval is waited out here: 100
        // ms of a finished run costs no frame, and the alternatives are a dash or a ratio of two
        // reads a microsecond apart, which is 0 % or 100 % and neither of them true.
        {
            static ProcessMonitor monitor;
            monitor.read(report.proc_percent, report.mem_mb);
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            monitor.read_now(report.proc_percent, report.mem_mb);
        }
        // The session's shard waits, from `core/shard_lock.hpp`'s non-draining tally: every
        // contended acquisition, and the longest one.
        {
            uint64_t lock_waits = 0;
            uint64_t lock_worst_ns = 0;
            VoxelEngine::shard_lock_totals::read(lock_waits, lock_worst_ns);
            report.lock_waits = lock_waits;
            report.lock_worst_us = static_cast<double>(lock_worst_ns) / 1000.0;
            report.locks_measured = true;
        }
        std::printf("[v1] report:\n");
        for (int32_t row = 0; row < farlands::ui::debug_report::kRowCount; ++row) {
            const std::string value = farlands::ui::debug_report::row_value(row, report);
            std::printf("[v1]   %s: %s\n", farlands::ui::debug_report::row_label(row),
                        value.empty() ? "-" : value.c_str());
        }
        std::printf("[v1] locks: %llu waits, %.0f us worst\n",
                    static_cast<unsigned long long>(report.lock_waits), report.lock_worst_us);
        // The two engine monitors as a line of their own, because the page's rows print when it is
        // opened and this is the run's one reading of both. `debug/system_stats*` is in V1's link
        // now (`CMakeLists.txt`'s core sources), so the rows read a number or a dash that means
        // the platform could not answer.
        char proc_text[32] = "-";
        char mem_text[32] = "-";
        if (report.proc_percent >= 0.0) {
            std::snprintf(proc_text, sizeof proc_text, "%.0f %%", report.proc_percent);
        }
        if (report.mem_mb > 0.0) {
            std::snprintf(mem_text, sizeof mem_text, "%.0f MB", report.mem_mb);
        }
        std::printf("[v1] monitors: proc %s, mem %s (this process, over 100 ms)\n", proc_text,
                    mem_text);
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

namespace {

// The one log a run has, and the clock its `t=` counts from. `started` is separate from `on` so a
// log turned on before the first frame still starts at that frame's clock.
farlands::ui::spike_log::Log g_spike{};
bool g_spike_started = false;
double g_spike_clock = 0.0;
int32_t g_spike_bodies = 0;
// The summary the last `/spikes off` wrote, appended to the file under the lines.
std::string g_spike_tail;
// Where the file lands once the platform has rewritten the prefix; the summary says this rather
// than the `user://` form, because it is the path a reader can open.
constexpr const char* kSpikeShownPath = "userdata/spikes.log";

// The whole file, rewritten: the header, the ring's lines oldest first, and the summary when the
// log has been turned off. A spike log is a few kilobytes, so a rewrite is cheaper than an
// append path the platform does not have.
void write_spike_file() {
    char header[128] = {};
    std::snprintf(header, sizeof header,
                  "# spike log: threshold %.1fx median and +%.1f ms; bodies: %d",
                  farlands::ui::spike_log::kRatio, farlands::ui::spike_log::kMinExtraMs,
                  g_spike_bodies);
    std::string text(header);
    text += '\n';
    for (int32_t i = 0; i < g_spike.line_count; ++i) {
        text += farlands::ui::spike_log::line_at(g_spike, i);
        text += '\n';
    }
    if (!g_spike_tail.empty()) {
        text += g_spike_tail;
        text += '\n';
    }
    if (!farlands::active_platform().write_bytes(farlands::ui::spike_log::kPath, text.data(),
                                                 text.size())) {
        std::printf("[v1] spikes: %s could not be written\n", kSpikeShownPath);
        std::fflush(stdout);
    }
}

} // namespace

void spike_note_frame(double ms, double seconds, int32_t bodies, int32_t awake) {
    g_spike_clock = seconds;
    if (!g_spike.on) return;
    if (!g_spike_started) {
        farlands::ui::spike_log::reset(g_spike, seconds);
        g_spike.on = true;
        g_spike_started = true;
    }
    std::string line;
    if (farlands::ui::spike_log::note(g_spike, ms, seconds,
                                      farlands::ui::spike_log::Extras{bodies, awake}, line)) {
        write_spike_file();
    }
}

bool spike_logging() { return g_spike.on; }

std::string spike_set(bool on, int32_t bodies) {
    if (on) {
        farlands::ui::spike_log::reset(g_spike, g_spike_clock);
        g_spike.on = true;
        g_spike_started = true;
        g_spike_bodies = bodies;
        g_spike_tail.clear();
        write_spike_file();
        std::printf("[v1] spikes: on, threshold %.1fx median and +%.1f ms, %s\n",
                    farlands::ui::spike_log::kRatio, farlands::ui::spike_log::kMinExtraMs,
                    kSpikeShownPath);
        std::fflush(stdout);
        return std::string();
    }
    const std::string summary =
        farlands::ui::spike_log::format_summary(g_spike, kSpikeShownPath);
    if (!g_spike.on) return summary;
    g_spike.on = false;
    // The summary goes into the file too, as the game's own does, under the lines it summarises.
    g_spike_tail = "# " + summary;
    write_spike_file();
    std::printf("[v1] spikes: off, %s\n", summary.c_str());
    std::fflush(stdout);
    return summary;
}

std::string spike_command(bool on, int32_t bodies) {
    if (on) {
        (void)spike_set(true, bodies);
        return chat_world::spikes_on(bodies);
    }
    return chat_world::spikes_off(spike_set(false, bodies));
}

void print_run_tail(StreamedWorld* streamed, VoxelEngine::Inventory& inventory,
                    const Options& options, const Camera& camera, float flew_start_x,
                    uint32_t flew_frames, uint32_t measured_frames,
                    const float view_projection[16]) {
    if (streamed != nullptr) {
        streamed->save_state(inventory);
        streamed->print_summary();
        streamed->print_region_cull(view_projection);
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
