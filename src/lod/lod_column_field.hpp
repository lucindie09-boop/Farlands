#ifndef FARLANDS_LOD_COLUMN_FIELD_HPP
#define FARLANDS_LOD_COLUMN_FIELD_HPP

#include "core/block_types.hpp"
#include "lod/lod_surface.hpp"

#include <array>
#include <cstdint>
#include <functional>

namespace VoxelEngine {

class BlendLattice;
class ChunkGenerator;

namespace lod {

// Path B's far field (docs/lod-modes.md): instead of a smooth heightfield, the
// far terrain is a field of solid BOXES — one per grid cell, sampled from the
// world seed — so the mesh wears real block identities (the biome's surface
// block on top, its subsurface on the sides) rather than one texture per
// biome. This file is the engine-free half: the column sample and the mesher.
//
// A column owns one spacing x spacing cell of world. Its top is FLAT at
// surface_y — the same height convention SurfaceSample.height uses, the
// topmost solid block's own y — so adjacent columns of different heights meet
// in a step, and the step's exposed face is the higher column's side: a skirt
// quad on the shared edge plane spanning the height difference. Every grid
// edge whose two columns differ emits exactly one skirt, from the higher
// column's side_block, so the union of boxes' boundary is closed: skirt tops
// meet the higher top quad's edge, skirt bottoms meet the lower top quad's
// edge, and perpendicular skirts share the vertical segment at each grid
// vertex. No bottoms are emitted — nothing sees them.
//
// Water follows the existing mode's rule: a column whose water level stands
// above its surface emits its sheet over the whole cell and no ground (the
// sea floor is under an opaque quad either way), while its skirts still draw —
// a cliff under the sea keeps its sides.

// One sampled column. `surface_y` is the top-face height in blocks, the same
// number SurfaceSample.height carries; `water_y` is the water surface height
// or kNoWater; the two blocks are the identities the chunk writer would place
// (surface on top, subsurface on the sides — the underwater surface block for
// a flooded column's sides).
struct FarColumn {
    int32_t surface_y = 0;
    float water_y = kNoWater;
    BlockID top_block = 0;
    BlockID side_block = 0;
    // False when the column could not be sampled — outside the world or a
    // generator that answered nothing. The cell is a hole: no top, and no
    // skirt is emitted on an edge whose two columns are not both valid.
    bool valid = false;
};

using ColumnSampler = std::function<FarColumn(int32_t x, int32_t z)>;

// Resolves a block to a texture-array layer for one face, in the registry's
// texture_indices order (+X, -X, +Y, -Y, +Z, -Z — so top is 2 and the sides are
// 0, 1, 4, 5). The engine side binds this to BlockRegistry::get_block_fast;
// empty means layer 0 everywhere, which is what the geometry tests use.
using BlockLayerFn = std::function<uint8_t(BlockID block, uint8_t face)>;

// The column field's sampler: one shaped-column stack plus a density march,
// then the chunk writer's own block rules — so a FarColumn names the blocks
// the world would actually generate. `blend` may be null (the exact
// single-point path) or a region BlendLattice the caller built over the area
// being sampled; the lattice's node means agree with the exact path to float
// rounding.
FarColumn sample_far_column(const ChunkGenerator& gen, int32_t x, int32_t z,
                            const BlendLattice* blend = nullptr);

// Builds the mesh for `cells_x` x `cells_z` columns of `spacing` blocks each,
// whose min corner is (origin_x, origin_z). Column (i, j) is sampled at the
// centre of its cell — (origin + i*spacing + spacing/2, same for z) — and the
// sampler is also asked for the one-cell apron on every side, because a skirt
// belongs to the HIGHER of the two columns an edge joins and the higher one
// can be the neighbour's. Apron columns are never meshed themselves; they only
// lend their heights and side blocks to the edge skirts.
//
// `neighbour_spacing` is the spacing of the tile across each edge, in the
// order -x, +x, -z, +z with 0 for "no tile there" — the same contract
// build_tile_mesh uses. Column centres at two spacings never coincide, so a
// boundary shared with a COARSER neighbour cannot be closed by the apron
// trick: this (finer) tile owns that wall instead, emitting one skirt per edge
// segment that pairs the edge column with the coarse column sampled at the
// neighbour's own grid position, and the coarser tile emits nothing on the
// edge. A FINER neighbour owns its side the same way, so this tile skips it.
//
// Output is the same deindexed TileMesh the heightfield builder produces, so
// the upload and draw paths need nothing new: tops wear top_block's +Y layer,
// skirts wear side_block's layer for the face they look along, water wears
// water_layer. Tops take the column's concavity occlusion as their shade;
// skirts take the axis constant of the direction they face.
TileMesh build_column_field_mesh(int32_t origin_x, int32_t origin_z,
                                 int32_t cells_x, int32_t cells_z, int32_t spacing,
                                 const ColumnSampler& sample, uint8_t water_layer,
                                 const BlockLayerFn& block_layer = {},
                                 const std::array<int32_t, 4>& neighbour_spacing = {});

} // namespace lod
} // namespace VoxelEngine

#endif // FARLANDS_LOD_COLUMN_FIELD_HPP
