#ifndef FARLANDS_WORLDGEN_FILES_HPP
#define FARLANDS_WORLDGEN_FILES_HPP

// The worldgen configuration a session generates from: the three data documents,
// read off disk through the platform (`res://` maps to the client's data dir).
//
// A standalone run has no packed data file, so the bytes come from a plain read
// and go into the same parsers; nothing here parses JSON itself.
//
// Why it matters: without `biomes.json` there is no ocean, so no column is ever below sea
// level and the world has no surface water at all. A world generated without this file is
// a different world, whatever the seed says.

#include "core/terrain_params.hpp"
#include "worldgen/biome_config.hpp"
#include "worldgen/chunk_generator.hpp"
#include "worldgen/vegetation_config.hpp"

#include <cstdint>

namespace VoxelEngine {

struct WorldGenConfig {
    TerrainParams terrain;
    BiomeConfig biomes;
    VegetationConfig vegetation;
};

// Read the three documents. A missing or unparseable file leaves that piece at its
// default, which is what the biomes loader does (the others keep whatever
// they had), and says so on stderr so a run cannot quietly generate the wrong world.
[[nodiscard]] bool load_worldgen(WorldGenConfig& out);

// `set_biome_size`: biome_size plus the climate scales derived
// from it (base / size). The client sets 0.25 at startup; a world.meta
// load then re-applies the saved value through the same path, so the scales stored
// in the file are never read back -- they are always derived.
void set_biome_size(TerrainParams& terrain, float size);

// A generator configured from the same documents. Returned by value so a caller
// needs one line rather than a load and three setters.
[[nodiscard]] ChunkGenerator make_generator();

// The nearest column whose biome is `name`, within `max_radius_blocks`, from the
// biome search: 16-block rings with an early exit and a bounded probe budget, which skips the patch
// underfoot (standing in the biome you ask for answers a column beyond it). The radius a run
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
[[nodiscard]] BiomeAnswer nearest_biome(const ChunkGenerator& generator,
                                        const char* name, int32_t x, int32_t z,
                                        int32_t max_radius_blocks);

// The two lines a run prints, so a headless log proves both answers.
void print_biome_at(const ChunkGenerator& generator, int32_t x, int32_t z);
void print_nearest_biome(const ChunkGenerator& generator, const char* name,
                         int32_t x, int32_t z);

} // namespace VoxelEngine

#endif // FARLANDS_WORLDGEN_FILES_HPP
