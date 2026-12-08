// The engine side of the frame report, and the controller's report text.
//
// Two jobs that both need the engine and neither of which may sit in `src/engine`:
//
//   * `GodotRenderStatsSource` -- the viewport's measured timings and the engine's own
//     monitors, behind the interface the controller holds (`RenderStatsSource`). The
//     three bodies are the ones `engine/voxel_engine_report.cpp` used to carry.
//   * The controller's five report getters -- `PerfReport::build` answers in a
//     `godot::String` because the debug half of the tree is engine-side, so the text
//     is made here and converted to the core's string on the way out.

#include "godot_bindings/render_stats_source_godot.hpp"

#include "engine/voxel_engine_controller.hpp"

#include "debug/perf_report.hpp"
#include "mesh/mesh_builder.hpp"
#include "worldgen/chunk_generator.hpp"

#include <algorithm>
#include <utility>

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/performance.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/viewport.hpp>

namespace VoxelEngine {

using namespace godot;

void GodotRenderStatsSource::attach() {
    viewport_ = node_ ? node_->get_viewport() : nullptr;
    if (!viewport_) return;
    if (RenderingServer* rs = RenderingServer::get_singleton()) {
        rs->viewport_set_measure_render_time(viewport_->get_viewport_rid(), true);
    }
}

FrameRenderStats GodotRenderStatsSource::sample_render_stats() const {
    FrameRenderStats stats;
    if (!viewport_) return stats;
    RenderingServer* rs = RenderingServer::get_singleton();
    if (!rs) return stats;
    const RID viewport_rid = viewport_->get_viewport_rid();
    stats.setup_cpu_ms = rs->get_frame_setup_time_cpu();
    stats.render_cpu_ms = rs->viewport_get_measured_render_time_cpu(viewport_rid);
    stats.render_gpu_ms = rs->viewport_get_measured_render_time_gpu(viewport_rid);
    if (Performance* perf = Performance::get_singleton()) {
        const auto count = [perf](Performance::Monitor monitor) {
            return static_cast<uint64_t>(std::max(0.0, perf->get_monitor(monitor)));
        };
        stats.draw_calls = count(Performance::RENDER_TOTAL_DRAW_CALLS_IN_FRAME);
        stats.objects = count(Performance::RENDER_TOTAL_OBJECTS_IN_FRAME);
        stats.primitives = count(Performance::RENDER_TOTAL_PRIMITIVES_IN_FRAME);
    }
    return stats;
}

FrameEngineStats GodotRenderStatsSource::sample_engine_stats() const {
    FrameEngineStats stats;
    if (Performance* perf = Performance::get_singleton()) {
        const auto ms = [perf](Performance::Monitor monitor) {
            return std::max(0.0, static_cast<double>(perf->get_monitor(monitor))) * 1000.0;
        };
        stats.process_ms = ms(Performance::TIME_PROCESS);
        stats.physics_ms = ms(Performance::TIME_PHYSICS_PROCESS);
        stats.navigation_ms = ms(Performance::TIME_NAVIGATION_PROCESS);
    }
    return stats;
}

// ---------------------------------------------------------------------------
// The controller's report text
// ---------------------------------------------------------------------------

farlands::String VoxelEngineController::get_performance_report() {
    // The far mode's own ledger, merged into the render stats here rather than read
    // out of the grid inside PerfReport: the debug half of the tree does not include
    // the far mode's own header, and a report that skipped it would show the frame's
    // world half as the whole frame.
    WorldRenderStats render_stats = mesh_manager.gather_render_stats();
    const LodGrid::Stats far = lod_grid.gather_stats();
    render_stats.far_grid_tiles = far.tiles_live;
    render_stats.far_grid_built = far.tiles_built;
    render_stats.far_grid_draw_calls = far.draw_calls;
    render_stats.far_grid_quads = far.quads;
    render_stats.far_grid_vertices = far.vertices;
    render_stats.far_grid_columns_sampled = far.columns_sampled;
    render_stats.far_grid_cache_hits = far.cache_hits;
    render_stats.far_grid_merge_ms_per_frame = far.merge_ms_per_frame;
    String report = PerfReport::build(
        frame_time_accumulator,
        frame_count,
        2.0, // hardcoded interval
        chunks_processed_total,
        chunks_processed_last_interval,
        perf_timer,
        thread_pool ? thread_pool->get_worker_count() : 0,
        thread_pool ? thread_pool->get_queue_size() : 0,
        chunk_world.get_scheduler().generating_count(),
        chunk_world.get_scheduler().completed_chunk_count(),
        chunk_world.get_chunk_map().size(),
        render_stats,
        &chunk_world.get_chunk_map()
    );
    // The completion drain's downstream queues. The completed-chunk depth above
    // says how much generation is waiting to install; these say whether the wait
    // is in the light stages, the worker light results, or the dirty-mark pass.
    report += "  Light stages:   " + String::num_int64(static_cast<int64_t>(chunk_world.pending_lighting_count())) + "\n";
    report += "  Light results:  " + String::num_int64(static_cast<int64_t>(chunk_world.get_scheduler().completed_light_count())) + "\n";
    report += "  Dirty stages:   " + String::num_int64(static_cast<int64_t>(chunk_world.pending_dirty_stage_count())) + "\n";
    // Reset diagnostics. These are the queues a world clear has to empty; the
    // cross-boundary list in particular used to survive it and make the second
    // fill dirty-mesh the first fill's rim.
    report += "  Pending vegetation: " + String::num_int64(static_cast<int64_t>(chunk_world.pending_vegetation_chunk_count())) + " chunks\n";
    report += "  Vegetation placements: " + String::num_int64(static_cast<int64_t>(chunk_world.pending_vegetation_placement_count())) + "\n";
    report += "  Cross remesh: " + String::num_int64(static_cast<int64_t>(chunk_world.pending_cross_remesh_count())) + " requests\n";
    report += "  Scheduler claimed: " + String::num_int64(static_cast<int64_t>(chunk_world.get_scheduler().claimed_count())) + "\n";
    report += "  Completed meshes: " + String::num_int64(static_cast<int64_t>(chunk_world.get_scheduler().completed_mesh_count())) + "\n";
    chunks_processed_last_interval = chunks_processed_total;
    frame_count = 0;
    frame_time_accumulator = 0.0;
    perf_timer.reset_all();
    // Start a new delta baseline; the captured history stays, so a dump after
    // this report can still describe the frames that produced it.
    frame_capture.restart_baseline();
    MeshBuilder::get_perf_timer().reset_all();
    ChunkGenerator::get_perf_timer().reset_all();
    MeshBuilder::reset_vertex_tracking();
    MeshBuilder::reset_greedy_vertical_stats();
    const CharString utf8 = report.utf8();
    return farlands::String(utf8.get_data());
}

farlands::String VoxelEngineController::get_light_profile_report() {
    return farlands::String(chunk_world.get_light_profile_report());
}

farlands::String VoxelEngineController::get_generation_path_report() {
    return farlands::String(chunk_world.get_generation_path_report());
}

farlands::String VoxelEngineController::get_install_profile_report() {
    return farlands::String(chunk_world.get_install_profile_report());
}

farlands::String VoxelEngineController::get_slow_frame_report(int32_t frames, double slow_frame_ms) {
    return frame_capture.describe_window(perf_timer, frames, slow_frame_ms);
}

} // namespace VoxelEngine
