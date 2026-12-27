// The debug pages' contents. See vk_scene_pages.hpp.

#include "src/client/app/vk_scene_pages.hpp"

#include "src/client/app/vk_hud.hpp"
#include "src/client/mobs/vk_mobs.hpp"
#include "src/client/platform/vk_monitor.hpp"
#include "src/client/render/vk_scene_stats.hpp"
#include "src/client/render/vk_stream.hpp"

#include "core/shard_lock.hpp"

#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

void fill_debug_pages(Hud& hud, const MobSim& mobs, const Camera& camera, double frame_ms,
                      double gpu_ms, int32_t draws, StreamedWorld* streamed,
                      const std::vector<GpuPassTime>& gpu_passes) {
    // The P page is the game's report page (`debug_screen_internal.hpp` kReportInterval): it is
    // refreshed every 2 s while it is up, never while it is hidden, and at once when it opens.
    // Every row comes from one refresh, so no two rows change at different intervals.
    constexpr double kReportInterval = 2.0;
    static double timer = 0.0;
    static bool open_before = false;
    if (!hud.debug_open() || !hud.debug_report_page()) {
        open_before = false;
        timer = 0.0;
        return;
    }
    if (open_before) {
        timer += frame_ms > 0.0 ? frame_ms / 1000.0 : 0.0;
        if (timer < kReportInterval) {
            return;
        }
    }
    open_before = true;
    timer = 0.0;

    // The F3 mob page: the crowd's own numbers, from the crowd.
    farlands::ui::debug_mobs::Readings readings;
    readings.bodies = mobs.alive_count();
    readings.asleep = mobs.asleep_count();
    readings.awake = readings.bodies - readings.asleep;
    readings.torches = mobs.torches_carried();
    readings.routes = mobs.routes_drained();
    readings.nearest = mobs.nearest_distance(farlands::Vec3{camera.x, camera.y, camera.z});
    readings.has_nearest = readings.bodies > 0;
    // One row a body, in spawn order, up to the page's own eight: the crowd's positions are what
    // it already hands out, and the distance is the measure `nearest` uses. A body's name and
    // state are not reachable from here -- the crowd keeps them in its private bodies -- so the
    // row says which body it is by its index, not by a name it guessed.
    readings.body_rows = 0;
    int32_t body_rows = mobs.alive_count();
    if (body_rows > farlands::ui::debug_mobs::kMaxBodyRows) {
        body_rows = farlands::ui::debug_mobs::kMaxBodyRows;
    }
    for (int32_t i = 0; i < body_rows; ++i) {
        const farlands::Vec3 feet = mobs.body_feet(i);
        const double dx = static_cast<double>(feet.x) - static_cast<double>(camera.x);
        const double dy = static_cast<double>(feet.y) - static_cast<double>(camera.y);
        const double dz = static_cast<double>(feet.z) - static_cast<double>(camera.z);
        farlands::ui::debug_mobs::BodyRow& row = readings.rows[i];
        row.used = true;
        std::snprintf(row.name, sizeof row.name, "body %d", i);
        row.distance = static_cast<float>(std::sqrt(dx * dx + dy * dy + dz * dz));
        ++readings.body_rows;
    }
    hud.set_debug_mobs(readings);

    // The P page: the device's counters and the streamer's timings, the objects the frame drew,
    // the session's shard waits, and this process's own CPU share and working set.
    farlands::ui::debug_report::Readings report;
    report.frame_ms = frame_ms;
    report.gpu_ms = gpu_ms;
    report.draws = draws;
    report.surfaces = draws;
    report.chunks = streamed != nullptr ? streamed->totals().resident_chunks : 0;
    report.fill_ms = streamed != nullptr ? streamed->totals().fill_ms : -1.0;
    report.mesh_ms = -1.0;
    // What the frame drew, which V1 does know, and the session's shard waits for the `Locks` row.
    // `Proc` and `Mem` come from the platform reader at the binding's own 500 ms interval, so the
    // monitor outlives the frame: a share is a change between two of these refreshes.
    report.objects = draws;
    {
        shared_process_monitor().read(report.proc_percent, report.mem_mb);
    }
    {
        uint64_t lock_waits = 0;
        uint64_t lock_worst_ns = 0;
        VoxelEngine::shard_lock_totals::read(lock_waits, lock_worst_ns);
        report.lock_waits = lock_waits;
        report.lock_worst_us = static_cast<double>(lock_worst_ns) / 1000.0;
        report.locks_measured = true;
    }
    // The GPU pass split, capped at the page's own row bound: a pass the run did
    // not time (a device without timestamp queries) leaves the count at zero.
    report.pass_count = 0;
    for (const GpuPassTime& pass : gpu_passes) {
        if (report.pass_count >= farlands::ui::debug_report::kMaxPassRows) {
            break;
        }
        report.pass_names[report.pass_count] = pass.name;
        report.pass_ms[report.pass_count] = pass.ms;
        ++report.pass_count;
    }
    hud.set_debug_report(report);
}

} // namespace detail
} // namespace vk1
