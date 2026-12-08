#ifndef FARLANDS_RENDER_STATS_SOURCE_GODOT_HPP
#define FARLANDS_RENDER_STATS_SOURCE_GODOT_HPP

// The engine's side of the frame report: the viewport's measured timings and the
// engine's own monitors, behind the interface `src/engine/render_stats_source.hpp`
// defines so that the controller holds no engine pointer.
//
// The bodies are the ones that used to live in `engine/voxel_engine_report.cpp`
// (`bind_render_viewport`, `sample_render_stats`, `sample_engine_stats`), moved here
// unchanged: this is the side that owns a Node and its Viewport.

#include "engine/render_stats_source.hpp"

namespace godot {
class Node;
class Viewport;
} // namespace godot

namespace VoxelEngine {

class GodotRenderStatsSource final : public RenderStatsSource {
public:
    explicit GodotRenderStatsSource(godot::Node* node) : node_(node) {}

    // Turns the viewport's render-time measurement on. Called once, when the owner
    // enters the tree, so the numbers below are not zero.
    void attach() override;

    [[nodiscard]] FrameRenderStats sample_render_stats() const override;
    [[nodiscard]] FrameEngineStats sample_engine_stats() const override;

private:
    godot::Node* node_ = nullptr;
    godot::Viewport* viewport_ = nullptr;
};

} // namespace VoxelEngine

#endif // FARLANDS_RENDER_STATS_SOURCE_GODOT_HPP
