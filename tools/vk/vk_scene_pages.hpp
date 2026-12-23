#pragma once

// The two debug pages' contents, filled from what a frame already has.
//
// Split out of `vk_scene_session.cpp` when that file reached the line cap, along the responsibility
// the split should follow: the session moves data between the frame's parts, and this file decides
// what the F3 mob page and the P report show. Nothing here draws and nothing here samples: every
// number is one the crowd or the streamer already counted.

#include <cstdint>

namespace vk1 {
namespace detail {

class Hud;
class MobSim;
class StreamedWorld;
struct Camera;

// One body's row a crowd body (up to the page's own eight), and the P page's counters: the
// frame's times, what it drew, the streamer's chunks and fill, and the session's shard waits.
// `Proc` and `Mem` stay a dash because their reader is not in V1's link.
void fill_debug_pages(Hud& hud, const MobSim& mobs, const Camera& camera, double frame_ms,
                      double gpu_ms, int32_t draws, StreamedWorld* streamed);

} // namespace detail
} // namespace vk1
