#ifndef FARLANDS_BLOCK_TYPES_IDS_HPP
#define FARLANDS_BLOCK_TYPES_IDS_HPP

#include <cstdint>

namespace VoxelEngine {

using BlockID = uint16_t;

// -----------------------------------------------------------------------------
// Common Block IDs
// -----------------------------------------------------------------------------
namespace BlockIDs {
    constexpr BlockID AIR            = 0;
    constexpr BlockID STONE          = 1;
    constexpr BlockID DIRT           = 2;
    constexpr BlockID GRASS          = 3;
    constexpr BlockID SAND           = 4;
    constexpr BlockID SURFACE_WATER  = 5;
    constexpr BlockID WATER          = 6;
    constexpr BlockID WOOD           = 7;
    constexpr BlockID LEAVES         = 8;
    constexpr BlockID BEDROCK        = 9;
    constexpr BlockID MUD            = 10;
    constexpr BlockID WET_SAND       = 11;
    constexpr BlockID MUD_FULL       = 12;
    constexpr BlockID WET_SAND_FULL  = 13;
    constexpr BlockID LIGHT_BLOCK    = 14;
    constexpr BlockID LIGHT_RED      = 15;
    constexpr BlockID LIGHT_GREEN    = 16;
    constexpr BlockID LIGHT_BLUE     = 17;
    constexpr BlockID SNOW           = 18;
    constexpr BlockID GRAVEL         = 19;
    constexpr BlockID CACTUS         = 20;
    constexpr BlockID OAK_SLAB       = 21;
    constexpr BlockID OAK_SLAB_TOP   = 22;
    constexpr BlockID OAK_STAIRS_N     = 23;
    constexpr BlockID OAK_FENCE      = 24;
    constexpr BlockID OAK_WALL_N     = 25;
    constexpr BlockID OAK_DOUBLE_SLAB = 26;
    constexpr BlockID OAK_STAIRS_S     = 27;
    constexpr BlockID OAK_STAIRS_E     = 28;
    constexpr BlockID OAK_STAIRS_W     = 29;
    constexpr BlockID OAK_STAIRS_N_UP  = 30;
    constexpr BlockID OAK_STAIRS_S_UP  = 31;
    constexpr BlockID OAK_STAIRS_E_UP  = 32;
    constexpr BlockID OAK_STAIRS_W_UP  = 33;
    constexpr BlockID OAK_WALL_S     = 34;
    constexpr BlockID OAK_WALL_E     = 35;
    constexpr BlockID OAK_WALL_W     = 36;
    constexpr BlockID OAK_WALL_FULL  = 37;
    constexpr BlockID COAL_ORE       = 39;
    constexpr BlockID GOLD_ORE       = 40;
    constexpr BlockID ICE            = 41;
    constexpr BlockID CRAFTING_TABLE = 42;
    constexpr BlockID OAK_STUMP      = 43;
    constexpr BlockID OAK_STUMP_TOP   = 44;
    constexpr BlockID OAK_STUMP_DOUBLE = 45;
    // Liquids a build file brought with it, left still: the same substances as
    // water/lava/acid with no fluid state, so the simulation never touches them.
    // Their ids are their position in data/block_definitions.json, which is why
    // they sit at the end of it.
    constexpr BlockID SURFACE_LAVA   = 141;
    constexpr BlockID SURFACE_ACID   = 142;
    constexpr BlockID SANDSTONE      = 183;
    constexpr BlockID RED_SANDSTONE  = 184;
}

} // namespace VoxelEngine

#endif // FARLANDS_BLOCK_TYPES_IDS_HPP
