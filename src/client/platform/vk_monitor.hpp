#ifndef FARLANDS_VK_MONITOR_HPP
#define FARLANDS_VK_MONITOR_HPP

// -----------------------------------------------------------------------------
// This process's own CPU share and working set, for the P page's `Proc` and `Mem` rows.
//
// The game samples at 500 ms and caches (`debug/system_stats_binding.cpp`), because the OS
// answers a percentage from an interval: two reads too close together divide a few ticks of
// process time by a few ticks of wall time and report 0 or 100, neither of which the process
// was doing. The same interval here, and the same rule -- the first read only seeds the CPU
// baseline and leaves the share alone.
//
// The working set needs no interval: it is one read of what is resident now, so it is taken
// every time the caller asks.
// -----------------------------------------------------------------------------

#include "debug/system_stats.hpp"

#include <chrono>
#include <cstdint>

namespace vk1 {
namespace detail {

// The interval the CPU counters need behind them before a share is stable.
inline constexpr std::uint64_t kMonitorIntervalUsec = 500'000;

[[nodiscard]] inline std::uint64_t monitor_now_usec() {
    using steady = std::chrono::steady_clock;
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(steady::now().time_since_epoch())
            .count());
}

class ProcessMonitor {
public:
    // `proc_percent` and `mem_mb` are left as they were when the platform cannot answer, so a
    // caller's dash survives a failed read rather than becoming a zero nobody measured. Between
    // samples the LAST share is answered, not a dash: the readout publishes on its own interval,
    // and a fresh -1 every other publish is what made the CPU row flash.
    void read(double& proc_percent, double& mem_mb) {
        read_memory(mem_mb);
        const std::uint64_t now = monitor_now_usec();
        if (!seeded_ || now - last_usec_ >= kMonitorIntervalUsec) {
            last_usec_ = now;
            sample_cpu();
        }
        proc_percent = proc_percent_;
    }

    // One reading now, whatever the interval: the report line asks for it after the run, where
    // the caller has already waited the interval out.
    void read_now(double& proc_percent, double& mem_mb) {
        read_memory(mem_mb);
        last_usec_ = monitor_now_usec();
        sample_cpu();
        proc_percent = proc_percent_;
    }

    // Open the platform's GPU counters once, at startup, behind the loading screen: the first
    // collection is where the OS builds their instance list (hundreds of ms on Windows), and
    // paying it on the first F3 open costs a third of a second of frame time
    // (`debug_screen_sections.cpp::warm_stats`). The monitor stays unseeded, so the panel's
    // first open takes a fresh baseline the normal way.
    void warm_gpu() {
        double value = -1.0;
        (void)farlands::platform_gpu_percent(value);
    }

    // This process's own GPU share, 0..100, sampled at the same 500 ms interval. Only called
    // while the F3 panel is up: a run with the panel closed should not pay the collection.
    // Leaves `gpu_percent` at -1 when the platform has no per-process counter (Linux) or the
    // first collection only seeded the counters.
    void read_gpu(double& gpu_percent) {
        const std::uint64_t now = monitor_now_usec();
        if (gpu_seeded_ && now - gpu_last_usec_ < kMonitorIntervalUsec) {
            gpu_percent = gpu_percent_;
            return;
        }
        gpu_seeded_ = true;
        gpu_last_usec_ = now;
        double value = -1.0;
        if (farlands::platform_gpu_percent(value)) {
            gpu_percent_ = value;
        }
        gpu_percent = gpu_percent_;
    }

private:
    void read_memory(double& mem_mb) {
        std::uint64_t bytes = 0;
        if (farlands::platform_working_set_bytes(bytes) && bytes > 0) {
            mem_mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
        }
    }

    void sample_cpu() {
        farlands::CpuSample current;
        if (!farlands::platform_cpu_sample(current)) {
            return;
        }
        if (seeded_) {
            proc_percent_ = static_cast<double>(current.percent_since(previous_));
        }
        previous_ = current;
        seeded_ = true;
    }

    farlands::CpuSample previous_{};
    double proc_percent_ = -1.0;
    std::uint64_t last_usec_ = 0;
    bool seeded_ = false;
    double gpu_percent_ = -1.0;
    std::uint64_t gpu_last_usec_ = 0;
    bool gpu_seeded_ = false;
};

// One monitor for the whole process: the P page and the F3 panel ask in the same frame, and
// two samplers would each hold their own 500 ms baseline and report two different shares.
[[nodiscard]] inline ProcessMonitor& shared_process_monitor() {
    static ProcessMonitor monitor;
    return monitor;
}

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MONITOR_HPP
