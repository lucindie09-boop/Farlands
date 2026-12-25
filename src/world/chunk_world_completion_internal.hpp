#ifndef FARLANDS_CHUNK_WORLD_COMPLETION_INTERNAL_HPP
#define FARLANDS_CHUNK_WORLD_COMPLETION_INTERNAL_HPP

#include "world/install_profile.hpp"

#include <chrono>
#include <cstdint>

namespace VoxelEngine {

// Shared state for one process_completed_chunks drain: the budget clock and
// the per-frame stage counters the light, dirty and install stages all spend.
// The stages live in chunk_world_completion_{light,dirty,install}.cpp; the
// orchestrator in chunk_world.cpp fills this in and loops until the budget
// or the queues run out.
struct CompletionDrainState {
    uint64_t epoch = 0;
    double budget_ms = 0.0;
    std::chrono::high_resolution_clock::time_point start{};
    int32_t installs_this_frame = 0;
    int32_t lights_this_frame = 0;
    int32_t dirties_this_frame = 0;
    int32_t installed_count = 0;
    int32_t dynamic_max_installs = 0;
    int32_t dynamic_max_lighting = 0;
    int32_t dynamic_max_dirty = 0;
    int32_t player_cx = 0;
    int32_t player_cy = 0;
    int32_t player_cz = 0;
};

// Times one stage branch of the completion drain into the install profile.
// The lap lands on scope exit, so every `continue` in the branch is covered;
// with the profile off it takes no clock reading at all.
class ScopedStageLap {
public:
    ScopedStageLap(InstallProfile& profile, InstallProfile::Phase phase, const bool& empty)
        : profile_(profile), phase_(phase), empty_(empty), on_(InstallProfile::enabled()) {
        if (on_) start_ = std::chrono::steady_clock::now();
    }
    ~ScopedStageLap() {
        if (on_) profile_.lap_elapsed(phase_, empty_, start_);
    }
    ScopedStageLap(const ScopedStageLap&) = delete;
    ScopedStageLap& operator=(const ScopedStageLap&) = delete;

private:
    InstallProfile& profile_;
    InstallProfile::Phase phase_;
    const bool& empty_;
    bool on_;
    std::chrono::steady_clock::time_point start_{};
};

} // namespace VoxelEngine

#endif // FARLANDS_CHUNK_WORLD_COMPLETION_INTERNAL_HPP
