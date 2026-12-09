#ifndef FARLANDS_VK_SCENE_REPORT_HPP
#define FARLANDS_VK_SCENE_REPORT_HPP

// What a run prints about itself: the present mode it actually got, and the frame
// statistics -- averages, hitches, the cull ratio and the shard holds.
//
// Moved out of vk_scene.cpp, which is at its line cap, and moving it here is also the
// right home: nothing in the frame loop reads a report line.

#include "tools/vk/vk_options.hpp"
#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_scene_stats.hpp"

#include <vulkan/vulkan.h>

namespace VoxelEngine {
class Inventory;
}

namespace vk1 {
namespace detail {

// The mode the swapchain was created with, as the line spells it.
const char* present_mode_name(VkPresentModeKHR mode);

// The run's numbers, under `label`. Called every second and once at the end.
void print_stats(const char* label, const FrameStats& stats, const SceneBounds& bounds);

class StreamedWorld;

// What the run says about the world it leaves behind when it ends: the save it wrote,
// the world's own summary, and the flight line when the run was a `--fly` one. Moved
// out of vk_scene.cpp's tail, which is at its line cap, and it is the same calls in the
// same order -- the split moves text before it changes any.
void print_run_tail(StreamedWorld* streamed, VoxelEngine::Inventory& inventory,
                    const Options& options, const Camera& camera, float flew_start_x,
                    uint32_t flew_frames, uint32_t measured_frames);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_REPORT_HPP
