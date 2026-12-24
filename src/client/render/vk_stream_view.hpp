#ifndef FARLANDS_VK_STREAM_VIEW_HPP
#define FARLANDS_VK_STREAM_VIEW_HPP

// The two headless questions V1 asks of a built world: is there any water at the surface,
// and what block is at this cell.
//
// Free functions over the map, not members of `StreamedWorld`, because that is all they
// need: a map, a reach and a sea level. Both exist for the same reason -- a scripted run
// cannot steer a camera by eye, so it has to be told where to look, and a run that writes
// a save has to be able to read one block back.

#include <cstdint>

namespace VoxelEngine {
class ChunkMap;
class ChunkWorld;
class PerformanceTimer;
}

namespace vk1 {
namespace detail {

// Walks the ring on a 4-block grid and prints the highest water surface in it, with the
// ring's surface range and the sea level beside it: "no water" alone reads as a bug, and
// the range is the answer (no column of this seed sits below sea level).
void print_water_ring(VoxelEngine::ChunkMap& map, int32_t reach_blocks, double sea_level);

// One world cell's id and name.
void print_world_block(VoxelEngine::ChunkWorld& world, int32_t x, int32_t y, int32_t z);

// The performance timer's report under `label`, its own title line dropped because the
// label says which half of the run these numbers describe. Indented, so the timer's rows
// read as one block rather than as lines of the run's log.
void print_perf_timings(const VoxelEngine::PerformanceTimer& timer, const char* label);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_STREAM_VIEW_HPP
