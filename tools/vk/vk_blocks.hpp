#ifndef FARLANDS_VK_BLOCKS_HPP
#define FARLANDS_VK_BLOCKS_HPP

namespace vk1::detail {

// The block table the rest of V1 reads: the game's own `data/block_definitions.json`,
// loaded through the game's own parser. The built-in `initialize_default_blocks()`
// table is a subset -- it has stone, dirt, grass and sand but no oak planks and no
// crafting table -- so the recipes, which name the game's blocks, would all be
// skipped against it. Call once, before anything asks for a block; later calls are
// no-ops. When the file is missing the defaults are used, which keeps a V1 run
// without the data directory from stopping.
bool load_block_table();

} // namespace vk1::detail

#endif // FARLANDS_VK_BLOCKS_HPP
