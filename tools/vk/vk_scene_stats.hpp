#ifndef FARLANDS_VK_SCENE_STATS_HPP
#define FARLANDS_VK_SCENE_STATS_HPP

// Frame statistics, moved out of `vk_scene.cpp` so that file stays under the 500-line
// cap as the measurement flags grow. The move is verbatim; the one addition is
// `unbounded`, which counts the surfaces drawn without ever being tested.

#include <algorithm>
#include <cstdint>

namespace vk1 {

// One run's frame times. Wall time is what the loop saw; GPU time is the frame's
// own timestamps, so the two together say whether a frame is waiting on the GPU or
// on the display.
struct FrameStats {
    uint32_t frames = 0;
    double wall_ms = 0.0;
    double worst_ms = 0.0;
    double gpu_ms = 0.0;
    double gpu_worst_ms = 0.0;
    uint32_t draws = 0;
    uint32_t vertices = 0;
    uint32_t triangles = 0;
    // The frustum test's own numbers for the last frame, kept the same way the draw
    // counts are: what the summary reports is that frame's picture of the world.
    uint32_t tested = 0;
    uint32_t culled = 0;
    // Surfaces drawn without ever being tested, because their mesh never got a box.
    // They are inside `draws` and outside `tested`, so the cull percentage is a
    // percentage of the tests run and not of the frame.
    uint32_t unbounded = 0;
    // The average and the worst frame say nothing about how often a frame is slow, and
    // "fly without hitches" is a question about the count, not the mean. Two fixed
    // thresholds rather than a flag: 16.7 ms is one frame at 60 Hz and 33.3 ms is two,
    // so a run says how many frames a player would have felt as a stutter.
    uint32_t over_60hz = 0;
    uint32_t over_30hz = 0;

    void add(double frame_ms, double frame_gpu_ms, uint32_t frame_draws, uint32_t frame_vertices,
             uint32_t frame_triangles, uint32_t frame_tested, uint32_t frame_culled,
             uint32_t frame_unbounded) {
        tested = frame_tested;
        culled = frame_culled;
        unbounded = frame_unbounded;
        ++frames;
        wall_ms += frame_ms;
        worst_ms = std::max(worst_ms, frame_ms);
        if (frame_ms > 16.67) ++over_60hz;
        if (frame_ms > 33.33) ++over_30hz;
        gpu_ms += frame_gpu_ms;
        gpu_worst_ms = std::max(gpu_worst_ms, frame_gpu_ms);
        draws = frame_draws;
        vertices = frame_vertices;
        triangles = frame_triangles;
    }

    double average() const { return frames > 0 ? wall_ms / static_cast<double>(frames) : 0.0; }
    double gpu_average() const { return frames > 0 ? gpu_ms / static_cast<double>(frames) : 0.0; }
};

} // namespace vk1

#endif // FARLANDS_VK_SCENE_STATS_HPP
