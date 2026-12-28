#include "world/chunk_world.hpp"

#include "world/chunk_world_completion_internal.hpp"
#include "world/chunk_world_install_budget.hpp"

#include <cstdlib>
#include <cctype>
#include <string>
#include <algorithm>

namespace VoxelEngine {

ChunkWorld::ChunkWorld() {
    // The eroded macro-terrain field is the default terrain source; its bake
    // runs on the cache's own thread so construction stays cheap. Disable with
    // FARLANDS_ERODED_FIELD=0 for the procedural fallback (probes, debugging,
    // or a machine that cannot spare the ~120 MB per cached region).
    static const bool enabled = [] {
        // NOLINTNEXTLINE(concurrency-mt-unsafe) - read once at construction, env is fixed
        const char* raw = std::getenv("FARLANDS_ERODED_FIELD");
        if (raw == nullptr || raw[0] == '\0') return true;
        std::string value(raw);
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        });
        return value != "0" && value != "false" && value != "no" && value != "off";
    }();
    if (enabled) {
        field_cache_ = std::make_shared<ErodedFieldCache>(ErodedFieldCache::Config{0});
    }
}

// Main-thread half of ChunkWorld — see chunk_world_generate.cpp for the
// worker-side generation closure. The drain's three stages live in
// chunk_world_completion_{light,dirty,install}.cpp; this is the budget loop
// that runs them in order until the budget or the queues run out.
int32_t ChunkWorld::process_completed_chunks(uint64_t epoch, double budget_ms, int32_t max_installs, int32_t max_lighting, int32_t max_dirties, int32_t player_cx, int32_t player_cy, int32_t player_cz, int32_t render_distance) {
    // Hand finished cache regions to the pool before the empty fast path: a
    // fill's last region would otherwise sit in RAM until the next install.
    terrain_cache.tick(thread_pool);

    // Fast path: skip the loop entirely if nothing is pending and the scheduler is empty.
    if (pending_chunk_lighting.empty() && pending_chunk_dirty_mesh.empty() && pending_chunk_installs.empty() &&
        chunk_scheduler.completed_chunk_count() == 0) {
        return 0;
    }

    CompletionDrainState drain;
    drain.epoch = epoch;
    drain.dynamic_max_installs = max_installs;
    drain.dynamic_max_lighting = max_lighting;
    drain.dynamic_max_dirty = max_dirties;
    drain.player_cx = player_cx;
    drain.player_cy = player_cy;
    drain.player_cz = player_cz;
    drain.budget_ms = effective_completion_budget_ms(
        chunk_scheduler.generating_count(), chunk_scheduler.completed_chunk_count(),
        pending_chunk_lighting.size(), pending_chunk_dirty_mesh.size(), budget_ms);
    drain.start = std::chrono::high_resolution_clock::now();

    while (true) {
        auto current_time = std::chrono::high_resolution_clock::now();
        double elapsed_ms = std::chrono::duration<double, std::milli>(current_time - drain.start).count();
        if (elapsed_ms >= drain.budget_ms) break;

        // Poll completed light propagations (fire-and-forget worker results)
        drain_completed_light_results(drain);
        if (stage_pending_light(drain)) continue;
        if (stage_pending_dirty(drain)) continue;
        if (!stage_pending_install(drain)) break;
    }

    drain_cross_boundary_and_prune(player_cx, player_cy, player_cz, render_distance);

    return drain.installed_count;
}

} // namespace VoxelEngine
