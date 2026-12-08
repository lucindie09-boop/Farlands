#ifndef FARLANDS_MESH_REBUILD_SLOWLOG_HPP
#define FARLANDS_MESH_REBUILD_SLOWLOG_HPP

// The slow-rebuild log: one line for a rebuild that cost more than kSlowRebuildMs,
// naming where the time went and what the lookups waited behind.
//
// It lives here rather than inside rebuild_chunk_mesh because that file is at its
// line cap, and because the log outlived its first purpose: it began as evidence
// for what a slow *frame* was made of, and now also carries the shard-wait
// attribution that says which exclusive section a rebuild's lookups queued behind.
//
// Everything here is evidence. A `Guard` snapshots the perf timer's per-stage
// totals and this thread's shard waits on construction, and prints on destruction
// when the total crossed the threshold — which is why the function's early returns
// need no special case. It changes nothing it measures.

#include "mesh/mesh_manager_internal.hpp"
#include "core/performance_timer.hpp"
#include "core/shard_lock.hpp"

#include <chrono>
#include <cstdio>

namespace VoxelEngine::rebuild_slowlog {

// A rebuild runs on the main thread — its callers are the mesh queue and the
// rebuild-all pass — so these need no atomics and nothing in the engine reads them.
inline int64_t g_rebuilds_seen = 0;
inline int64_t g_lines = 0;
inline bool g_capped = false;

// One line per rebuild, so a 21 ms outlier can be placed relative to the fill.
[[nodiscard]] inline int64_t next_serial() { return ++g_rebuilds_seen; }

class [[nodiscard]] Guard {
public:
    Guard(PerformanceTimer* timer, const MeshManager::MeshPopOutcomes& outcomes,
          ChunkRenderData* const* data, ChunkRenderData* const* neighbours,
          int32_t cx, int32_t cy, int32_t cz)
        : timer_(timer), outcomes_(outcomes), before_(outcomes), data_(data),
          neighbours_(neighbours), cx_(cx), cy_(cy), cz_(cz), serial_(next_serial()),
          start_(std::chrono::steady_clock::now()), waits_before_(shard_wait::snapshot()),
          tick_(rebuild_timing::frame_tick()), at_ms_(rebuild_timing::offset_ms()) {
        for (int32_t i = 0; i < kRebuildStageCount; ++i) {
            stages_[i] = timer_ != nullptr ? timer_->get_total_ms(kRebuildStages[i].id) : 0.0;
        }
    }
    ~Guard();
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;

private:
    PerformanceTimer* timer_;
    const MeshManager::MeshPopOutcomes& outcomes_;
    MeshManager::MeshPopOutcomes before_; // copied: a delta, not a reading of live state
    ChunkRenderData* const* data_;
    ChunkRenderData* const* neighbours_;
    int32_t cx_, cy_, cz_;
    int64_t serial_;
    std::chrono::steady_clock::time_point start_;
    double stages_[kRebuildStageCount];
    shard_wait::Snapshot waits_before_;
    // Where in the frame's mesh phase this rebuild began: the queue pass it belongs to
    // and how far into that pass it was called. `end_` is read on the way out so a
    // rebuild that spans two passes is visible as `frame=N->M` rather than hidden.
    int64_t tick_;
    double at_ms_;
};

inline Guard::~Guard() {
    const double total = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start_).count();
    if (total < kSlowRebuildMs) {
        return;
    }
    if (g_lines >= kSlowRebuildPrintCap) {
        if (!g_capped) {
            g_capped = true;
            std::fprintf(stderr, "[slow-rebuild] print cap of %lld reached, no more lines\n",
                         static_cast<long long>(kSlowRebuildPrintCap));
        }
        return;
    }
    ++g_lines;
    // Which single outcome moved is the path the call took: exactly one of them
    // increments per entry, and none of them means the manager's own first gate
    // (no map) turned this call away.
    const char* path = "early";
    if (outcomes_.built != before_.built) path = "built";
    else if (outcomes_.clean != before_.clean) path = "clean";
    else if (outcomes_.distance != before_.distance) path = "distance";
    else if (outcomes_.air != before_.air) path = "air";
    else if (outcomes_.buried != before_.buried) path = "buried";
    else if (outcomes_.in_flight != before_.in_flight) path = "in-flight";
    else if (outcomes_.missing != before_.missing) path = "missing";
    else if (outcomes_.no_pipeline != before_.no_pipeline) path = "no-pipeline";
    int32_t present = 0;
    for (int32_t i = 0; i < 6; ++i) {
        if (neighbours_[i] != nullptr) ++present;
    }
    const size_t quads = (*data_) != nullptr ? (*data_)->cached_quads.size() : 0;
    // The waits this rebuild's own lookups did, and the writer section they queued
    // behind. `wait_kind=none` with a wait above zero is the case the marker cannot
    // name — a writer that released before the reader sampled, or one that entered
    // through a path this tree does not mark.
    const shard_wait::Delta waits = shard_wait::delta(waits_before_, shard_wait::snapshot());
    const int64_t end_tick = rebuild_timing::frame_tick();
    const double end_ms = rebuild_timing::offset_ms();
    std::fprintf(stderr,
                 "[slow-rebuild] #%lld %.2f ms chunk %d,%d,%d path=%s neighbours=%d/6 "
                 "last_quads=%zu waits=%llu waited=%.2f wait_kind=%s",
                 static_cast<long long>(serial_), total, cx_, cy_, cz_, path, present, quads,
                 static_cast<unsigned long long>(waits.waits),
                 static_cast<double>(waits.ns) / 1'000'000.0, shard_writer::name(waits.kind));
    // Where in the frame's mesh phase it ran. A rebuild belongs to the pass that called
    // it; if the pass changed while it ran (a rebuild that spans the boundary, or one
    // reached from the rebuild-all lap rather than the queue), the ticks differ and the
    // line says so instead of pretending the start tick still describes it.
    if (end_tick == tick_) {
        std::fprintf(stderr, " frame=%lld at=+%.2fms end=+%.2fms",
                     static_cast<long long>(tick_), at_ms_, end_ms);
    } else {
        std::fprintf(stderr, " frame=%lld->%lld at=+%.2fms end=+%.2fms",
                     static_cast<long long>(tick_), static_cast<long long>(end_tick),
                     at_ms_, end_ms);
    }
    for (int32_t i = 0; i < kRebuildStageCount; ++i) {
        if (timer_ == nullptr) break;
        const double spent = timer_->get_total_ms(kRebuildStages[i].id) - stages_[i];
        if (spent >= kSlowRebuildStageMs) {
            std::fprintf(stderr, " %s=%.2f", kRebuildStages[i].name, spent);
        }
    }
    std::fprintf(stderr, "\n");
}

} // namespace VoxelEngine::rebuild_slowlog

#endif // FARLANDS_MESH_REBUILD_SLOWLOG_HPP
