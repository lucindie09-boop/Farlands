#ifndef FARLANDS_VK_SCENE_REPORT_HPP
#define FARLANDS_VK_SCENE_REPORT_HPP

// What a run prints about itself: the present mode it actually got, and the frame
// statistics -- averages, hitches, the cull ratio and the shard holds.
//
// Moved out of vk_scene.cpp, which is at its line cap, and moving it here is also the
// right home: nothing in the frame loop reads a report line.

#include "src/client/platform/vk_options.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/render/vk_scene_stats.hpp"

#include <vulkan/vulkan.h>

namespace VoxelEngine {
class Inventory;
}

namespace vk1 {
class Context;
namespace detail {

// The mode the swapchain was created with, as the line spells it.
const char* present_mode_name(VkPresentModeKHR mode);

// The run's numbers, under `label`. Called every second and once at the end. `with_report` adds
// the P page's block, the lock row and the monitors, which are the end-of-run tail: the monitors'
// share needs a 100 ms wait between two reads, and a line printed every second must cost the frame
// nothing. False for the once-a-second line.
void print_stats(const char* label, const FrameStats& stats, const SceneBounds& bounds,
                 bool with_report = false, const Context* context = nullptr);

class StreamedWorld;

// What the run says about the world it leaves behind when it ends: the save it wrote,
// the world's own summary, and the flight line when the run was a `--fly` one. Moved
// out of vk_scene.cpp's tail, which is at its line cap, and it is the same calls in the
// same order -- the split moves text before it changes any.
void print_run_tail(StreamedWorld* streamed, VoxelEngine::Inventory& inventory,
                    const Options& options, const Camera& camera, float flew_start_x,
                    uint32_t flew_frames, uint32_t measured_frames,
                    const float view_projection[16]);

// The spike logger (`ui/spike_log.hpp`): `/spikes` turns it on, every frame is handed in here,
// and a spike writes one line to `user://spikes.log` through the platform. Off by default, and
// free while off: the frame is only counted when the log is on.
//
// `seconds` is the run's own clock, so the file's `t=` is the time since the log started rather
// than since the process did. `bodies` and `awake` are the crowd's counts, which V1 can measure
// and the game's line also carries.
void spike_note_frame(double ms, double seconds, int32_t bodies, int32_t awake);
[[nodiscard]] bool spike_logging();
// Turns the log on or off. On writes the file's header; off writes the summary into the file and
// returns it, which is the line `/spikes off` says. Off when it was already off returns the
// summary of what the last run of it saw, and writes nothing.
[[nodiscard]] std::string spike_set(bool on, int32_t bodies);
// The whole answer `/spikes on|off` says, in the chat's own words (`vk_chat_world.hpp`): the
// sentence that turns it on, or the summary that turns it off. One call for the chat's dispatch,
// so the wording and the logger cannot drift apart.
[[nodiscard]] std::string spike_command(bool on, int32_t bodies);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_REPORT_HPP
