#ifndef FARLANDS_BLOCK_TABLE_HPP
#define FARLANDS_BLOCK_TABLE_HPP

namespace VoxelEngine {

// The block table the rest of the client reads: the game's own
// `data/block_shapes.json` and `data/block_definitions.json`, loaded through the
// game's own parsers, in that order. The built-in `initialize_default_blocks()`
// table is a subset -- it has stone, dirt, grass and sand but no oak planks and
// no crafting table -- so the recipes, which name the game's blocks, would all
// be skipped against it. Call once, before anything asks for a block; later
// calls are no-ops. When a file is missing the defaults are used, which keeps a
// run without the data directory from stopping.
//
// The order is the whole point of the shapes half: `load_from_json` resolves a
// block's "shape" against the table, so loading the definitions first leaves
// every slab, stair, wall, fence and torch a full cube in the mesh, in
// collision and in the held block.
bool load_block_table();

} // namespace VoxelEngine

#endif // FARLANDS_BLOCK_TABLE_HPP
