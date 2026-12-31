#ifndef FARLANDS_BIOME_CONFIG_HPP
#define FARLANDS_BIOME_CONFIG_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "core/block_types.hpp"

namespace VoxelEngine {

// ---------------------------------------------------------------------------
// Biome definitions.
//
// The biome grid is a 2D (temperature, humidity) lookup gated by
// continentalness. This header owns the BiomeType enum plus the per-biome
// material / vegetation tables, which load from data/biomes.json — the single
// source of truth for biome tuning. Defaults mirror the historical hardcoded
// values so the JSON file is purely an override surface.
// ---------------------------------------------------------------------------
enum class BiomeType : uint8_t {
    Ocean = 0,
    Hills = 1,
    Plains = 2,
    Mountains = 3,
    Desert = 4,
    SnowyPlains = 5,
    Taiga = 6,
    AridPeaks = 7,
    SnowyPeaks = 8,
    Count = 9
};

// Per-biome surface materials (resolved block IDs from block_definitions.json).
struct BiomeSurface {
    BlockID surface              = BlockIDs::GRASS;
    BlockID subsurface            = BlockIDs::DIRT;
    BlockID near_water_surface    = BlockIDs::MUD;
    BlockID near_water_subsurface = BlockIDs::DIRT;
};

// Per-biome vegetation tuning.
struct BiomeVegetation {
    // Probability that a qualifying surface column grows a tree (0 = none).
    float tree_density = 0.0f;
    // Weighted variant pick: [oak, spruce]. Fixed-size, order-fixed contract
    // (index 0 = oak, index 1 = spruce). No birch — birch needs its own
    // block/texture definitions before it can be placed (vegetation_generator.cpp).
    std::array<float, 2> tree_variants{1.0f, 0.0f};
};

// Per-biome shape-envelope knob. 1.0 = neutral (the built-in band and
// strength range), 0 = the zone alters nothing, 2 = double the reach and
// displacement. Clamped to [0, 2] on load, because the density margin that
// chunk scheduling pads by grows with the widest band in the config.
//
// This is the only amplification knob left: terrain height relief is driven
// by the land shape's own hilliness field, and the 3D-shaping weirdness mask
// is derived from that same hilliness, so neither needs a per-biome factor.
struct BiomeAmplification {
    float weirdness_size = 1.0f;
};

// One entry per BiomeType value (index == static_cast<int>(BiomeType)).
struct BiomeConfig {
    // Block placed on ocean floors / under surface water.
    BlockID underwater_surface = BlockIDs::SAND;

    // 2D climate grid thresholds. Empirically ~0.43 / ~0.57 split the sampled
    // noise distribution into even thirds (see land_biome_from_grid).
    float temp_cold_max  = 0.43f;
    float temp_hot_min   = 0.57f;
    float hum_dry_max    = 0.43f;
    float hum_humid_min  = 0.57f;

    std::array<BiomeSurface, static_cast<size_t>(BiomeType::Count)> surfaces;
    std::array<BiomeVegetation, static_cast<size_t>(BiomeType::Count)> vegetation;
    std::array<BiomeAmplification, static_cast<size_t>(BiomeType::Count)> amplification;

    // Preferred climate profile for the biome — reference data for future
    // biome-selection logic; NOT consumed by generation. Values live in
    // data/biomes.json: preferred_continentalness / preferred_temperature /
    // preferred_humidity are the field values the biome would target
    // (0.5 = neutral in the [0,1] sampler range). Continentalness is a
    // placeholder profile for now: the sampler is still flat (0.5) and ocean
    // is decided by height, so these are only meaningful once continentalness
    // noise gates land vs ocean.
    std::array<float, static_cast<size_t>(BiomeType::Count)> preferred_continentalness;
    std::array<float, static_cast<size_t>(BiomeType::Count)> preferred_temperature;
    std::array<float, static_cast<size_t>(BiomeType::Count)> preferred_humidity;

    BiomeConfig();

    void reset_defaults();
    // Fills defaults first, then applies overrides from the JSON document. Pure:
    // no files and no engine, so the tools and the test binary read the same
    // bytes the game does. `text` does not have to be null-terminated.
    static bool load_from_text(const char* text, size_t length, BiomeConfig& out);
    // Reads `json_path` from disk, then load_from_text. The tools' and tests'
    // entry point; the game reads data/*.json through `FileAccess` instead,
    // which still works from inside an exported .pck.
    static bool load(const std::string& json_path, BiomeConfig& out);
};

// Canonical biome name (index == static_cast<int>(BiomeType)), matching the
// biome keys in data/biomes.json.
const char* biome_name(BiomeType b);

// Case-insensitive name -> enum lookup. Returns false for unknown names.
bool biome_from_name(const char* name, BiomeType& out);

} // namespace VoxelEngine

#endif // FARLANDS_BIOME_CONFIG_HPP
