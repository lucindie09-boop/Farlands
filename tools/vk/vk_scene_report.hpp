#ifndef FARLANDS_VK_SCENE_REPORT_HPP
#define FARLANDS_VK_SCENE_REPORT_HPP

// What a run prints about itself: the present mode it actually got, and the frame
// statistics -- averages, hitches, the cull ratio and the shard holds.
//
// Moved out of vk_scene.cpp, which is at its line cap, and moving it here is also the
// right home: nothing in the frame loop reads a report line.

#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_scene_stats.hpp"

#include <vulkan/vulkan.h>

namespace vk1 {
namespace detail {

// The mode the swapchain was created with, as the line spells it.
const char* present_mode_name(VkPresentModeKHR mode);

// The run's numbers, under `label`. Called every second and once at the end.
void print_stats(const char* label, const FrameStats& stats, const SceneBounds& bounds);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_REPORT_HPP
