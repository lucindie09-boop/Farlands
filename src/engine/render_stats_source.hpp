#ifndef FARLANDS_ENGINE_RENDER_STATS_SOURCE_HPP
#define FARLANDS_ENGINE_RENDER_STATS_SOURCE_HPP

// The engine's half of the frame report, behind an interface so that the controller
// holds no engine pointer.
//
// What the report needs from the engine is one viewport's measured timings and its
// own monitors, and both are engine objects: a `Viewport` and a `RenderingServer`.
// The binding implements this over them; `src/engine` sees three virtual functions and
// two plain structs (debug/frame_capture.hpp), which is the same shape the far field's
// presenter uses (`lod::Presenter`) for the same reason.

#include "debug/frame_capture.hpp"

namespace VoxelEngine {

class RenderStatsSource {
public:
    virtual ~RenderStatsSource() = default;

    // Called once, when the owner enters the tree: turn the viewport's render-time
    // measurement on so the numbers below are not zero.
    virtual void attach() = 0;

    // The renderer's own numbers for the frame just captured. Both return zeroed
    // structs when the engine has nothing to say, never a stale frame.
    [[nodiscard]] virtual FrameRenderStats sample_render_stats() const = 0;
    [[nodiscard]] virtual FrameEngineStats sample_engine_stats() const = 0;
};

} // namespace VoxelEngine

#endif // FARLANDS_ENGINE_RENDER_STATS_SOURCE_HPP
