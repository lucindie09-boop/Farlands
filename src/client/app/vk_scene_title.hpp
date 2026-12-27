#ifndef FARLANDS_VK_SCENE_TITLE_HPP
#define FARLANDS_VK_SCENE_TITLE_HPP

// -----------------------------------------------------------------------------
// The title's three per-frame jobs, split out of `vk_scene.cpp` at the line cap.
//
// The menu layer's reveal, the boot line the title draws and a thrown stack are all
// transitions: they happen between the world's update and the frame's draw, and none of
// them is a rule of its own. Keeping them here leaves the driver's loop as the order the
// frame happens in, which is what that file is for.
// -----------------------------------------------------------------------------

#include "ui/boot_phase.hpp"

#include <cstdint>

namespace VoxelEngine {
class ItemDrops;
struct MobBody;
class MobSim;
class MobTarget;
class MobSpawner;
struct ItemDrop;
struct StreamTotals;
} // namespace VoxelEngine

namespace vk1 {
namespace detail {
using VoxelEngine::ItemDrops;
using VoxelEngine::MobBody;
using VoxelEngine::MobSim;
using VoxelEngine::MobTarget;
using VoxelEngine::MobSpawner;
using VoxelEngine::ItemDrop;


struct Camera;   // a struct in vk_scene.hpp: the class-key is part of the mangled name
class Launcher;

// The title's page of black: 1 when the title closes, eased to 0 over the run's reveal
// time. Returns the new remaining time and sets the cover it implies.
[[nodiscard]] float advance_title_cover(Launcher& launcher, bool title_before, bool title_up,
                                        float cover_fade, double dt);

// The five boot names, read from the streamer's own counters. Sets the launcher's phase
// and prints one line per change, so a run shows the world coming up behind the title.
void report_boot_phase(Launcher& launcher, const VoxelEngine::StreamTotals& totals,
                       farlands::ui::BootPhase& phase);

// A dropped stack leaves the eye along the look ray at a hand's throw, through the same
// drop list `--drop` fills.
void spawn_drop(ItemDrops& drops, int32_t block_id, int32_t count, const Camera& camera);

// `--third-person`: the scripted run asks for the view and the log says which it got.
void request_third_person(Camera& camera, bool on);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_TITLE_HPP
