// The measurement-only budget overrides WorldUpdater used to apply inside its
// constructor. Moved here when world_updater.cpp reached the 500-line cap, and
// extended with the main-thread install clock: at six workers an install costs
// 36 us while the fill's finished-to-installed latency averages 61 ms, so the
// frame budget that walks the drain -- not the per-install work -- is what
// paces the fill there.

#include "world/world_updater.hpp"
#include "world/world_updater_internal.hpp"

#include "mesh/mesh_manager.hpp"
#include "core/performance_timer.hpp"

#include <algorithm>
#include <chrono>

namespace VoxelEngine {

double WorldUpdater::process_mesh_budgets(bool /*is_editor*/, uint64_t epoch, uint64_t& chunks_processed_total,
                                          int32_t active_render_distance, double delta) {
    const int32_t loaded_count_post = static_cast<int32_t>(chunk_world->get_chunk_map().size());
    const size_t generating_count = chunk_world->get_scheduler().generating_count();
    const size_t completed_count = chunk_world->get_scheduler().completed_chunk_count();
    const bool pending_mesh = mesh_manager && mesh_manager->has_pending_mesh_work();

    // Phase one is the chunk load. Keep the gameplay mesh budgets there: the
    // loading mesh budget competes with the completion/light work on the main
    // thread and made the chunk count settle later (9.86 s vs 6.01 s measured).
    // Phase two is the mesh/far tail, after generation has gone quiet; that is
    // where the larger budgets are useful and cannot delay the chunk map.
    // The fill is settled when the walk has spent its list and nothing is left
    // in generation or completion. This is exact at any render distance, unlike
    // the old `loaded >= loading_threshold` gate: at RD 4 the whole disc is
    // below 500 chunks, so that gate never fired and the hold never released.
    const bool queues_idle = generating_count == 0 && completed_count == 0;
    fill_settled_ = loaded_count_post > 0 && queues_idle &&
                    generation_pass_complete &&
                    sweep_band_frontier >= sweep_columns.size();
    // The band is armed for exactly one fill: the first settle disarms it for the
    // rest of the session (see the field). Walking at 25 blocks/s keeps
    // fill_settled_ false on and off, so this cannot be "the fill is running".
    if (fill_settled_) initial_fill_band_ = false;
    const bool fill_settled = fill_settled_;
    // The latch's transitions live in LoadingLatch (tested without a world);
    // this pass supplies the frame's inputs and reads the budget it selects.
    const bool is_initial_loading =
        initial_loading_latch_.tick(delta, fill_settled, pending_mesh);
    // The loading clocks share kLoadingDrainWindowMs across the phases below;
    // the fill's own budgets are untouched. Returns the window's spend so the
    // caller can hand the far-visibility walk what is left of it.
    const auto drain_window_start = std::chrono::steady_clock::now();
    const auto drain_remaining = [&]() {
        return std::max(0.0, kLoadingDrainWindowMs -
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - drain_window_start).count());
    };
    const bool pipelines_busy = generating_count > 0 || completed_count > 0 || pending_mesh;

    const size_t worker_count = thread_pool ? thread_pool->get_worker_count() : 0;
    const bool hold_allowed = budgets.hold_mesh_force ||
        worker_count >= static_cast<size_t>(budgets.hold_mesh_min_workers);
    const bool hold_mesh =
        initial_mesh_hold_.tick(delta, budgets.hold_mesh_until_load_done && hold_allowed,
                                fill_settled);
    int32_t mesh_rebuild_budget = 0;
    int32_t upload_budget = 0;
    if (is_initial_loading) {
        mesh_rebuild_budget = budgets.mesh_rebuilds_loading;
        upload_budget = budgets.mesh_uploads_loading;
    } else if (pipelines_busy) {
        mesh_rebuild_budget = budgets.mesh_rebuilds_active;
        upload_budget = budgets.mesh_uploads_active;
    } else {
        mesh_rebuild_budget = budgets.mesh_rebuilds_idle;
        upload_budget = budgets.mesh_uploads_idle;
    }
    // A viewport-load budget scale used to sit here, driven by a visibility ratio
    // the retired frustum pass was meant to write. Nothing ever assigned it, so
    // the scale was a constant 1.0 — the budgets were never actually scaled, and
    // the dead computation is gone with the ratio (see set_frustum).

    // NOTE: a backlog-proportional mesh budget was tried here and reverted. The
    // reasoning was sound (the queue is saturated while the player moves, so a
    // bigger count drains it sooner) but the cost is on the main thread, and this
    // pass is not cheap per rebuild: every rebuild does 7 chunk lookups, and the
    // far-region share of the budget walks 64 chunks per scheduled region. Scaling
    // the count 4x took `dirty_mesh_queue` from a ~1.0 ms median to ~2.7 ms in a
    // live session with no visible gain, because the extra rebuilds are not more
    // terrain — they arrive in the same order, just sooner (see ARCHITECTURE.md).
    // The starvation fix (the queue's reserve) does not depend on this.

    {
        ScopedTimer t(*perf_timer, TimerID::ProcessCompletedChunks);
        // The fill is `!fill_settled`, not the latch: LoadingLatch is the
        // post-fill mesh drain, so keying the loading counts on it left the fill
        // running on the gameplay cap (the same trap the install clock hit).
        const bool loading_drain = !fill_settled || is_initial_loading;
        int32_t active_max = loading_drain ? budgets.chunk_completions_initial
                                           : budgets.chunk_completions_gameplay;
        // The render-distance clamp is a gameplay rule: a frame should not install
        // more chunks than the disc it is about to draw. While the fill runs there
        // is no disc to protect -- the fill is installing that disc -- and at RD 32
        // the clamp held installs to 48 a frame while the pool was finishing 80 and
        // the drain had 6 ms of clock to spend. 48 -> 128 with the in-flight set
        // opened measured load 2.72 s against 2.89-2.93 (11 workers), and 2.13 s at
        // 15 workers once all three gates were open. Shipped together with the
        // loading in-flight term: three pairs put load 2.66/2.61/2.68 s against
        // 3.18/3.15/3.13 and settle 2.84/2.81/2.72 against 3.22/3.17/3.09.
        int32_t scaled_completion_budget = loading_drain
            ? active_max
            : std::min(active_max + 16, active_render_distance + 16);
        if (loading_drain && budgets.chunk_completions_loading > 0) {
            scaled_completion_budget = budgets.chunk_completions_loading;
        }
        int32_t installed = chunk_world->process_completed_chunks(
            epoch,
            (!fill_settled || is_initial_loading)
                ? (is_initial_loading
                       ? std::min(budgets.processing_budget_loading_ms, drain_remaining())
                       : budgets.processing_budget_loading_ms)
                : budgets.processing_budget_ms,
            scaled_completion_budget,
            scaled_completion_budget,
            scaled_completion_budget,
            last_player_chunk_x,
            last_player_chunk_y,
            last_player_chunk_z,
            active_render_distance
        );
        chunks_processed_total += installed;
    }
    if (!hold_mesh) {
        {
            ScopedTimer t(*perf_timer, TimerID::ProcessCompletedMeshes);
            mesh_manager->process_completed_meshes(
                epoch,
                is_initial_loading
                    ? std::min(budgets.mesh_completion_budget_loading_ms, drain_remaining())
                    : budgets.mesh_completion_budget_ms,
                upload_budget,
                surface_materials_source ? surface_materials_source() : MeshSurfaceMaterials{}
            );
        }

        {
            ScopedTimer t(*perf_timer, TimerID::DirtyMeshQueue);
            const double mesh_queue_budget_ms = is_initial_loading
                ? std::min(budgets.mesh_queue_loading_budget_ms, drain_remaining())
                : budgets.mesh_queue_budget_ms;
            mesh_manager->process_queue(
                is_initial_loading ? budgets.mesh_rebuilds_immediate_loading
                                   : budgets.mesh_rebuilds_immediate,
                mesh_rebuild_budget,
                mesh_queue_budget_ms
            );
        }
    } else if (budgets.hold_mesh_partial > 0) {
        // The hold's one-shot batch makes the first terrain wait for the whole
        // chunk set. This arm lets the nearest chunks through under a tiny
        // budget; the queue is already visibility/distance ordered, so N spends
        // the frame on what the player sees first. It is deliberately much
        // smaller than the post-load 512 (the full overlap was slower).
        const int32_t partial = budgets.hold_mesh_partial;
        {
            ScopedTimer t(*perf_timer, TimerID::ProcessCompletedMeshes);
            mesh_manager->process_completed_meshes(
                epoch,
                budgets.mesh_completion_budget_ms,
                partial,
                surface_materials_source ? surface_materials_source() : MeshSurfaceMaterials{}
            );
        }
        {
            ScopedTimer t(*perf_timer, TimerID::DirtyMeshQueue);
            mesh_manager->process_queue(0, partial, budgets.mesh_queue_budget_ms);
        }
    }
    return std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - drain_window_start).count();
}

double apply_measurement_overrides(FrameBudgets& budgets) {
    // Measurement-only: one ceiling for the three post-load clocks. The shipping
    // value is 8 ms: the 1000 ms "effectively open" arm let a latch frame pop
    // hundreds of rebuilds and cost 50 ms+ frames mid-flight; the tail-clock A/B
    // (docs/streaming-notes.md) found no tail-duration cost to the ceiling, and the
    // vk fly A/B cut worst frames 51 -> 32 ms with zero over 33 ms.
    const double loading_tail_budget_ms =
        latch_seconds_from_env("FARLANDS_LOADING_TAIL_BUDGET_MS", 8.0);
    budgets.mesh_queue_loading_budget_ms = loading_tail_budget_ms;
    budgets.mesh_completion_budget_loading_ms = loading_tail_budget_ms;
    budgets.far_region_visibility_loading_budget_ms = loading_tail_budget_ms;
    // The shipping path leaves meshing to the post-load latch, so the fill's
    // first half is chunk admission and its second is the held mesh drain.
    // `FARLANDS_HOLD_MESH_UNTIL_LOADED=0` restores the overlap arm for an A/B.
    // NOLINTNEXTLINE(concurrency-mt-unsafe) - constructor only, before the pool starts
    const char* hold_mesh_env = std::getenv("FARLANDS_HOLD_MESH_UNTIL_LOADED");
    if (hold_mesh_env != nullptr) {
        if (hold_mesh_env[0] == '1' && hold_mesh_env[1] == '\0') {
            budgets.hold_mesh_until_load_done = true;
            budgets.hold_mesh_force = true;
        } else if (hold_mesh_env[0] == '0' && hold_mesh_env[1] == '\0') {
            budgets.hold_mesh_until_load_done = false;
        }
    }
    // The hold is one-shot but not unbounded: `FARLANDS_HOLD_MESH_MAX_SEC` is
    // the blank-world ceiling. It also covers a disc whose fill settles below
    // the old 500-chunk gate, which would otherwise never release the hold.
    const double hold_max_sec = latch_seconds_from_env("FARLANDS_HOLD_MESH_MAX_SEC", 2.0);
    budgets.hold_mesh_max_sec = hold_max_sec;
    budgets.hold_mesh_min_workers = static_cast<int32_t>(
        latch_seconds_from_env("FARLANDS_HOLD_MESH_MIN_WORKERS", 8.0));
    // The partial-hold arm: a small nearest-only mesh budget that runs while the
    // hold is still up. The A/B's first-visible result is in FrameBudgets; the
    // shipping default is two, and zero restores the all-or-nothing hold.
    budgets.hold_mesh_partial = static_cast<int32_t>(
        latch_seconds_from_env("FARLANDS_HOLD_MESH_PARTIAL", 2.0, true));
    // Measurement-only: the admission controller's per-chunk cost model and
    // its in-flight cap. Lower the cost and raise the cap together to ask what
    // the feed-forward rate is worth before changing the rule.
    budgets.generation_work_per_chunk_ms = latch_seconds_from_env("FARLANDS_GEN_WORK_PER_CHUNK_MS", 0.0);
    budgets.generation_chain_budget_ms = latch_seconds_from_env("FARLANDS_CHAIN_BUDGET_MS", 1.5, true);
    const int32_t inflight_override = static_cast<int32_t>(
        latch_seconds_from_env("FARLANDS_GEN_MAX_INFLIGHT", 0.0));
    budgets.generation_max_in_flight = inflight_override > 0 ? inflight_override : 0;
    // The held drain uploads at most this many completed meshes per frame while
    // the initial-loading latch is up. 512 finishes the held queue inside its
    // quiet window; `FARLANDS_MESH_UPLOADS_LOADING=N` overrides it for an A/B.
    // NOLINTNEXTLINE(concurrency-mt-unsafe) - constructor only, before the pool starts
    const char* uploads_env = std::getenv("FARLANDS_MESH_UPLOADS_LOADING");
    if (uploads_env != nullptr) {
        char* end = nullptr;
        const long requested = std::strtol(uploads_env, &end, 10);
        if (end != uploads_env && *end == '\0' && requested > 0) {
            budgets.mesh_uploads_loading = static_cast<int32_t>(requested);
        }
    }
    // The main-thread install clock. The drain's stage profile puts a real
    // install at ~36 us, so this budget (0.75 ms, which admits about twenty)
    // is the stop that matters; `FARLANDS_PROCESSING_BUDGET_MS` is the arm.
    budgets.processing_budget_ms =
        latch_seconds_from_env("FARLANDS_PROCESSING_BUDGET_MS", budgets.processing_budget_ms);
    // The loading-only clock: the 3.0 ms the six-worker A/B liked, separated so
    // the fill can have it without spending gameplay frames.
    budgets.processing_budget_loading_ms = latch_seconds_from_env(
        "FARLANDS_PROCESSING_BUDGET_LOADING_MS", budgets.processing_budget_loading_ms);
    // The fill's install cap, which the clock arm left as the next stop. 0 keeps
    // the derived min(active_max + 16, render_distance + 16).
    const int32_t install_cap = static_cast<int32_t>(
        latch_seconds_from_env("FARLANDS_INSTALL_CAP_LOADING", 0.0, true));
    budgets.chunk_completions_loading = install_cap > 0 ? install_cap : 0;
    // The underground fill's radius. 0 is a valid arm (no underground fill at
    // all) and is what measures the block's cost, so zero is allowed here.
    budgets.underground_fill_radius = static_cast<int32_t>(
        latch_seconds_from_env("FARLANDS_UNDERGROUND_FILL_RADIUS",
                               static_cast<double>(budgets.underground_fill_radius), true));
    // The unload drain's wall clock; zero leaves only the per-frame count.
    budgets.unload_budget_ms =
        latch_seconds_from_env("FARLANDS_UNLOAD_BUDGET_MS", budgets.unload_budget_ms, true);
    return hold_max_sec;
}

} // namespace VoxelEngine
