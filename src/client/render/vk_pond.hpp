#ifndef FARLANDS_VK_POND_HPP
#define FARLANDS_VK_POND_HPP

// -----------------------------------------------------------------------------
// A pond, dug into the world so a run has water in it.
//
// The world this build generates has no surface water within 30,000 blocks of the
// spawn: `--find-water` walked 37,249 columns of a 768-block ring and found not one
// liquid on top. That is the terrain's own answer, not a bug in the water material,
// but it leaves the port with nothing to show. So this fills a shallow basin through
// the game's own editor write path (`BlockEditor::place_block`: the locking, the light
// propagation and the dirty chunk are all that path's), and the mesher then draws it
// as the liquid it is, wearing the water material.
//
// The cells are the LIVE `water` source, not the still `surface_water` worldgen emits,
// because V1 now ticks the fluid simulation (`vk_stream.cpp` builds the state table and
// hands it to the updater). That is what makes a pond a check of the sim rather than a
// flat picture: the sheet holds, and its rim spreads outward as runoff -- a diamond of
// deepening water around the square -- until the flood comes to rest.
// -----------------------------------------------------------------------------

#include "src/client/render/vk_scene.hpp"

#include <cstdint>

namespace VoxelEngine {
class BlockEditor;
class ChunkMap;
}

namespace vk1 {
namespace detail {

// Fills the top layer of a square of `radius` blocks around (centre_x, centre_z) with
// still water, at the height of the centre column's own surface. Cells whose surface is
// not at that height are left alone, so the pond is one flat sheet and not a staircase.
// `surface_y` reports the height it used. Returns the count of cells written.
int32_t fill_pond(VoxelEngine::BlockEditor& editor, const VoxelEngine::ChunkMap& map,
                  int32_t centre_x, int32_t centre_z, int32_t radius, int32_t& surface_y);

// The frame path a run uses: pours once, at the camera's own column, and -- unless the
// run aimed the camera itself -- parks the eye above the sheet looking down at it.
// `done` is the caller's latch, so the pour happens on one frame and one frame only.
// Returns true on the frame it poured, for the caller's log ordering.
bool pour_once(VoxelEngine::BlockEditor& editor, const VoxelEngine::ChunkMap& map, Camera& camera,
               int32_t radius, bool keep_camera, bool& done);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_POND_HPP
