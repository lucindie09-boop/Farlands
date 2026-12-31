// The generator's set-up and its debug accessors: the constructor that builds
// the noise fields, the parameter/config accessors that rebuild them when the
// seed changes, and the *_debug forwarders the tools cross-check the
// chunk-cached path against. The samplers themselves live in
// chunk_generator_sampling.cpp.

#include "worldgen/chunk_generator.hpp"

namespace VoxelEngine {

// -------------------------------------------------------------------------
// Construction and configuration
// -------------------------------------------------------------------------
// The noise fields the samplers read are built here, and rebuilt when set_params
// changes the seed.

ChunkGenerator::ChunkGenerator(const TerrainParams& p)
    : terrain_noise(p.seed)
    , density_noise(p.seed + 7000)
    , weirdness_noise(p.seed + 9000)
    , temp_noise(p.seed + 3000)
    , humidity_noise(p.seed + 4000)
    , climate_warp_noise(p.seed + 5000)
    , forest_noise(p.seed + 11000)
    , params(p)
    , rng(p.seed)
    {
}

BiomeType ChunkGenerator::get_biome(int32_t world_x, int32_t world_z) const {
    // The biome is the column's first decision and only needs its climate and
    // macro surface: the density, lake and material work under it has no say.
    return classify_biome(world_x, world_z);
}

float ChunkGenerator::get_terrain_height(int32_t world_x, int32_t world_z) const {
    return sample_column(world_x, world_z).height;
}

// -------------------------------------------------------------------------
// Parameter management
// -------------------------------------------------------------------------
void ChunkGenerator::set_params(const TerrainParams& p) {
    bool seed_changed = (p.seed != params.seed);
    // The coast memo depends on the seed (terrain_noise), sea level, base
    // height and the land-warp amplitudes — everything rough_land_height
    // reads. Anything else (material tuning, climate scales, squish) leaves
    // it valid, so only clear when one of those moves.
    const CoastMemoKey key{p.seed, p.sea_level, p.height_base_y,
                           p.macro_warp_amp_x1, p.macro_warp_amp_z1,
                           p.macro_warp_amp_x2, p.macro_warp_amp_z2};
    const bool coast_changed =
        key.seed != coast_memo_key_.seed ||
        key.sea_level != coast_memo_key_.sea_level ||
        key.height_base_y != coast_memo_key_.height_base_y ||
        key.warp_x1 != coast_memo_key_.warp_x1 ||
        key.warp_z1 != coast_memo_key_.warp_z1 ||
        key.warp_x2 != coast_memo_key_.warp_x2 ||
        key.warp_z2 != coast_memo_key_.warp_z2;
    params = p;
    coast_memo_key_ = key;
    if (coast_changed) {
        coast_cells_.clear();
        coast_blur_cells_.clear();
    }
    // The land-node memo covers every field the sampler reads, so it keys
    // on the whole params fingerprint rather than a hand-kept subset.
    const uint64_t fingerprint = p.fingerprint();
    if (fingerprint != land_memo_fingerprint_) {
        land_node_cache_.clear();
        land_memo_fingerprint_ = fingerprint;
    }
    if (seed_changed) {
        terrain_noise     = FastNoise(p.seed);
        density_noise     = FastNoise(p.seed + 7000);
        weirdness_noise   = FastNoise(p.seed + 9000);
        temp_noise        = FastNoise(p.seed + 3000);
        humidity_noise    = FastNoise(p.seed + 4000);
        climate_warp_noise = FastNoise(p.seed + 5000);
        forest_noise        = FastNoise(p.seed + 11000);
        rng.seed(p.seed);
    }
}

const TerrainParams& ChunkGenerator::get_params() const {
    return params;
}

void ChunkGenerator::set_biome_config(const BiomeConfig& config) {
    biome_config = config;
}

const BiomeConfig& ChunkGenerator::get_biome_config() const {
    return biome_config;
}

void ChunkGenerator::set_vegetation_config(const VegetationConfig& config) {
    vegetation_config = config;
}

const VegetationConfig& ChunkGenerator::get_vegetation_config() const {
    return vegetation_config;
}

// -------------------------------------------------------------------------
// Debug accessors
// -------------------------------------------------------------------------
// Each one runs the same builders and samplers the chunk path runs, so a
// disagreement means the chunk path drifted rather than that these forwarders did.

float ChunkGenerator::sample_continentalness_debug(float x, float z) const {
    return sample_continentalness(x, z);
}

ChunkGenerator::ColumnSample ChunkGenerator::sample_column_debug(int32_t world_x, int32_t world_z) const {
    return sample_column(world_x, world_z);
}

float ChunkGenerator::sample_weirdness_debug(float x, float z) const {
    return sample_weirdness(x, z);
}

float ChunkGenerator::sample_temperature_debug(float x, float z) const {
    return sample_temperature(x, z);
}

float ChunkGenerator::sample_temperature_at_debug(float x, float z, float height) const {
    return temperature_at(x, z, height);
}

float ChunkGenerator::sample_humidity_debug(float x, float z) const {
    return sample_humidity(x, z);
}

float ChunkGenerator::sample_hilliness_debug(float x, float z) const {
    float land_height = 0.0f, hilliness = 0.0f, mountain = 0.0f, desert = 0.0f;
    float arid = 0.0f;
    float temperature = 0.0f, humidity = 0.0f;
    sample_land_shape(x, z, land_height, hilliness, mountain, desert, arid,
                      temperature, humidity);
    return hilliness;
}

float ChunkGenerator::sample_land_shape_debug(float x, float z) const {
    float land_height = 0.0f, hilliness = 0.0f, mountain = 0.0f, desert = 0.0f;
    float arid = 0.0f;
    float temperature = 0.0f, humidity = 0.0f;
    sample_land_shape(x, z, land_height, hilliness, mountain, desert, arid,
                      temperature, humidity);
    return land_height;
}

// Debug: macro land height and hilliness read through the chunk-cached
// lattice path (what generate_chunk uses), for cross-checking against the
// per-call sampler.
float ChunkGenerator::sample_land_shape_lattice_debug(int32_t chunk_x, int32_t chunk_z,
                                      int32_t wx, int32_t wz) const {
    ChunkGeneratorLattice lattice;
    lattice.build_land_shape(*this, chunk_x, chunk_z);
    return lattice.land_shape(wx, wz);
}

float ChunkGenerator::sample_hilliness_lattice_debug(int32_t chunk_x, int32_t chunk_z,
                                      int32_t wx, int32_t wz) const {
    ChunkGeneratorLattice lattice;
    lattice.build_land_shape(*this, chunk_x, chunk_z);
    return lattice.hilliness(wx, wz);
}

// Debug: blended amplification knobs at a column (per-call path).
BiomeAmplification ChunkGenerator::blend_amplification_debug(int32_t world_x, int32_t world_z) const {
    return blend_amplification_at(world_x, world_z);
}

// Debug: blended amplification read through the chunk-cached lattice path
// (what generate_chunk uses), for cross-checking against the per-call
// sampler.
BiomeAmplification ChunkGenerator::blend_amplification_lattice_debug(int32_t chunk_x, int32_t chunk_z,
                                                     int32_t wx, int32_t wz) const {
    ChunkGeneratorLattice lattice;
    lattice.build_land_shape(*this, chunk_x, chunk_z);
    lattice.build_amplification(*this, chunk_x, chunk_z);
    return lattice.amplification(wx, wz);
}

BiomeType ChunkGenerator::biome_from_climate_debug(float temperature, float humidity, float cont) const {
    return biome_from_climate(temperature, humidity, cont);
}

} // namespace VoxelEngine
