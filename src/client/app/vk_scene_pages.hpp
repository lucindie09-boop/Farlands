#pragma once

// The two debug pages' contents, filled from what a frame already has.
//
// Split out of `vk_scene_session.cpp` when that file reached the line cap, along the responsibility
// the split should follow: the session moves data between the frame's parts, and this file decides
// what the P page's report and mobs sections show (`debug_screen_report.cpp`). Nothing here draws
// and nothing here samples: every number is one the crowd or the streamer already counted.

#include <cstdint>
#include <vector>

namespace VoxelEngine {
class ItemDrops;
struct MobBody;
class MobSim;
class MobTarget;
class MobSpawner;
struct ItemDrop;
} // namespace VoxelEngine

namespace vk1 {

struct GpuPassTime;

namespace detail {
using VoxelEngine::ItemDrops;
using VoxelEngine::MobBody;
using VoxelEngine::MobSim;
using VoxelEngine::MobTarget;
using VoxelEngine::MobSpawner;
using VoxelEngine::ItemDrop;


class Hud;
class StreamedWorld;
struct Camera;

// One body's row a crowd body (up to the page's own eight), and the P page's counters: the
// frame's times, what it drew, the streamer's chunks and fill, and the session's shard waits.
// `gpu_passes` is the frame's own timestamp split (Context::last_gpu_passes), which the page
// lists under its fixed rows. `Proc` and `Mem` come from the platform reader (`vk_monitor.hpp`).
// Called every frame but refreshes only while the P page is open, once every 2 s (the game's
// report interval).
void fill_debug_pages(Hud& hud, const MobSim& mobs, const Camera& camera, double frame_ms,
                      double gpu_ms, int32_t draws, StreamedWorld* streamed,
                      const std::vector<GpuPassTime>& gpu_passes);

} // namespace detail
} // namespace vk1
