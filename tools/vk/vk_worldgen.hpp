#ifndef FARLANDS_VK_WORLDGEN_HPP
#define FARLANDS_VK_WORLDGEN_HPP

// The worldgen configuration V1 generates from: the game's own three documents, read off
// disk through the game's own loaders.
//
// The game's controller does this in `load_world_configs`
// (src/godot_bindings/voxel_engine_config_godot.cpp), reading `res://data/*.json` through
// FileAccess because an exported .pck has no disk path for them. V1 has no .pck, so the
// same bytes come from a plain read and go into the same parsers; nothing here parses JSON
// itself.
//
// Why it matters: without `biomes.json` there is no ocean, so no column is ever below sea
// level and the world has no surface water at all -- which is what the water commit found
// (37,249 columns of a 768-block ring, none liquid) and worked around by pouring a lake
// with `--pond`. A world generated without this file is not the game's world, whatever the
// seed says.

#include "core/terrain_params.hpp"
#include "worldgen/biome_config.hpp"
#include "worldgen/chunk_generator.hpp"
#include "worldgen/vegetation_config.hpp"

namespace vk1::detail {

struct WorldGenConfig {
    VoxelEngine::TerrainParams terrain;
    VoxelEngine::BiomeConfig biomes;
    VoxelEngine::VegetationConfig vegetation;
};

// Read the three documents. A missing or unparseable file leaves that piece at its
// default, which is what the game's own loader does for biomes (the others keep whatever
// they had), and says so on stderr so a run cannot quietly generate the wrong world.
[[nodiscard]] bool load_worldgen(WorldGenConfig& out);

// A generator configured the way the game configures its own. Returned by value so a caller
// needs one line rather than a load and three setters.
[[nodiscard]] VoxelEngine::ChunkGenerator make_generator();

} // namespace vk1::detail

#endif // FARLANDS_VK_WORLDGEN_HPP
