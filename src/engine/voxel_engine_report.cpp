// The controller's frame capture, which is the only piece of the report that belongs
// to the core: the numbers come from the engine through `RenderStatsSource`, and the
// text of the report itself is made in `src/godot_bindings/render_stats_source_godot.cpp`
// because `PerfReport` still answers in the engine's own string.
//
// Split out of voxel_engine_controller.cpp, which keeps the lifecycle, the per-frame
// update and the property surface.
#include "engine/voxel_engine_controller.hpp"

namespace VoxelEngine {

FrameCaptureGuard VoxelEngineController::begin_frame_capture(double delta) {
    // No source means no engine behind this controller (a probe or a test holding one
    // without a scene): both halves are zeroed rather than read through a null.
    if (render_stats_source_ == nullptr) {
        return FrameCaptureGuard(frame_capture, perf_timer, delta, FrameRenderStats{},
                                 FrameEngineStats{});
    }
    return FrameCaptureGuard(frame_capture, perf_timer, delta,
                             render_stats_source_->sample_render_stats(),
                             render_stats_source_->sample_engine_stats());
}

void VoxelEngineController::print_debug_info(double delta) {
    // Debug printing removed
}

} // namespace VoxelEngine
