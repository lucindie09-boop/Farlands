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

#include <cstdint>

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

// `WorldUpdater::set_biome_size`, ported: biome_size plus the climate scales derived
// from it (base / size). The game's Main.tscn ChunkManager sets 0.25; a world.meta
// load then re-applies the saved value through the same path, so the scales stored
// in the file are never read back -- they are always derived.
void set_biome_size(VoxelEngine::TerrainParams& terrain, float size);

// A generator configured the way the game configures its own. Returned by value so a caller
// needs one line rather than a load and three setters.
[[nodiscard]] VoxelEngine::ChunkGenerator make_generator();

// The biome at a world column, by the name `data/biomes.json` gives it. One call of the
// generator's own classifier, so this is the same answer a generated chunk uses.
[[nodiscard]] const char* biome_at(const VoxelEngine::ChunkGenerator& generator, int32_t x,
                                   int32_t z);

// The nearest column whose biome is `name`, within `max_radius_blocks`, from the game's own
// search: 16-block rings with an early exit and a bounded probe budget, which skips the patch
// underfoot (standing in the biome you ask for answers a column beyond it). The radius V1
// asks for is `biome_search::kRadiusBlocks`, the reach that budget covers in full.
struct BiomeAnswer {
    bool found = false;
    int32_t x = 0;
    int32_t z = 0;
    float height = 0.0f;    // the surface the teleport spot stands on
    int32_t distance = 0;   // Chebyshev blocks from the centre
    int32_t probes = 0;
    int32_t reached = 0;    // Chebyshev distance the walk covered before it stopped
    bool gave_up = false;   // the budget stopped the walk before the radius was covered
};
[[nodiscard]] BiomeAnswer nearest_biome(const VoxelEngine::ChunkGenerator& generator,
                                        const char* name, int32_t x, int32_t z,
                                        int32_t max_radius_blocks);

// The two lines a run prints, so a headless log proves both answers.
void print_biome_at(const VoxelEngine::ChunkGenerator& generator, int32_t x, int32_t z);
void print_nearest_biome(const VoxelEngine::ChunkGenerator& generator, const char* name,
                         int32_t x, int32_t z);

} // namespace vk1::detail

#endif // FARLANDS_VK_WORLDGEN_HPP
