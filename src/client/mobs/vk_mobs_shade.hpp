#ifndef FARLANDS_VK_MOBS_SHADE_HPP
#define FARLANDS_VK_MOBS_SHADE_HPP

// -----------------------------------------------------------------------------
// The light a mob body is drawn with, in three steps.
//
// A body is lit from the CELL it stands in -- the light of the ground under it, never a
// fixed studio light -- and each face is shaded with the terrain's own table, written as a
// continuous function of the normal because a body's normals turn as it walks.
//
// `src/client/mobs/vk_mobs.cpp` draws its parts through the overlay, which takes one colour a triangle, so
// the same three steps happen here on the CPU: read the cell's packed word, turn it into a colour
// through the mesher's brightness curve, and multiply by the face shade. The parts are still flat
// shaded a triangle -- a per-pixel sample needs a textured pipeline the overlay does not have -- but
// every triangle now takes the light of its own part's cell instead of one light for the body.
//
// Kept out of `vk_mobs.cpp` because that file is at its line cap, and here so a second consumer of a
// body shades it identically.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/chunk_map.hpp"
#include "core/light_packing.hpp"

#include <cstdint>

namespace vk1 {
namespace detail {
namespace mob_shade {

// A cell no light reached, or one whose chunk is not resident, reads 0 from the map. Open sky is
// what a body with no world at all is drawn in, and what the body used before the cell lookup.
constexpr uint16_t kOpenSkyWord = VoxelEngine::pack_light(15, 0, 0, 0);

// The packed light word of the cell a world position is in: the word the terrain's mesher and a
// dropped pile read (`ChunkMap::get_light_world`), so a body cannot disagree with the ground it
// stands on.
[[nodiscard]] uint16_t light_word_at(const VoxelEngine::ChunkMap& map, const farlands::Vec3& at);

// One cell's light as a colour to multiply a texel by: the block channels through the mesher's curve
// (`kBlockBrightness`, where a fully lit cell is 1.0), and the sky channel through that curve times
// the frame's daylight and tint. Per channel it is the brighter of the two, which is what the
// terrain's shader takes, so a body and the block beside it agree at any hour.
void cell_light(uint16_t word, float sky_intensity, const float sky_tint[3], float out_rgb[3]);

// One cell's light word as the pass's own `item_light` (rgb the block channels and a the sky
// channel, each through `kBlockBrightness`), so a body's primitives can take the one cell light
// instead of the pass reading a cell per triangle.
void cell_light_word(uint16_t word, float out_light[4]);

// The face shade: the terrain's own table -- top 1.0, bottom 0.5, +-X 0.6, +-Z 0.8 -- as a
// continuous function of the unit normal, so a face crossing between two of them slides instead of
// stepping a whole shade. `unit` must be the OUTWARD normal: the caller turns it, because a model's
// winding is the exporter's business and not the light's.
[[nodiscard]] float face_shade(const farlands::Vec3& unit);

// The hit flash's colour rule, shared by every CPU-lit body path so a body without
// the textured pass flashes the same colour a skinned one does: the brightest
// channel survives and the other two die, so the body reads as itself in red light
// rather than as a pasted red silhouette. `flash` is the window's 0..1; 0 changes
// nothing.
void hit_tint(float rgb[3], float flash);

} // namespace mob_shade
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOBS_SHADE_HPP
