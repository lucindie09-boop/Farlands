// The generator's climate samplers: continentalness, the climate domain
// warp, the latitude temperature field with its height lapse, the coast-
// blended humidity field, the per-node climate pair, and the temperature x
// humidity biome grid they feed (debug-only today — generation picks land
// biomes from hilliness). Split out of chunk_generator_sampling.cpp at the
// file-size cap; the declarations all live in chunk_generator_sampling.hpp.

#include "worldgen/chunk_generator.hpp"

namespace VoxelEngine {

// -------------------------------------------------------------------------
// Noise sampling
// -------------------------------------------------------------------------
// Continentalness: how "inland vs basin" a column is, [0,1]. This is the
// 12000-block base layer of the macro height stack — the layer that sets
// the broad elevation, so continents sit high and ocean basins low. The
// raw base noise is read directly (no domain warp: displacement is <1% of
// a 12000-block feature) and normalized around 0.5; the current sea-level
// margin puts the coast near cont ~0.39. Generation does not read it —
// biome selection comes from hilliness and oceans are the below-sea stage —
// so it survives only for the debug accessor.
float ChunkGenerator::sample_continentalness(float x, float z) const {
    const float raw = terrain_noise.noise_2d(x * 0.0000833f, z * 0.0000833f);
    return clamp01(raw * 0.5f + 0.5f);
}

// Recursive climate domain warp, mirroring the macro height warp: two
// octaves, the second read through the first's displacement, with x and z
// displaced by different amplitudes (anisotropic) so biome shapes get a
// directional grain instead of isotropic blobs. Frequencies are fixed
// (~25-block meander plus a ~10-block fine octave). Returns the
// displaced sample point.
void ChunkGenerator::warp_climate_point(float x, float z, float& out_x, float& out_z) const {
    float wx1 = climate_warp_noise.noise_2d(x * 0.04f, z * 0.04f) * params.climate_warp_amp_x1;
    float wz1 = climate_warp_noise.noise_2d((x + 5000.0f) * 0.04f, (z + 5000.0f) * 0.04f) * params.climate_warp_amp_z1;
    float wx2 = climate_warp_noise.noise_2d((x + wx1) * 0.1f, (z + wz1) * 0.1f) * params.climate_warp_amp_x2;
    float wz2 = climate_warp_noise.noise_2d((x + wx1 + 5000.0f) * 0.1f, (z + wz1 + 5000.0f) * 0.1f) * params.climate_warp_amp_z2;
    out_x = x + wx1 + wx2;
    out_z = z + wz1 + wz2;
}

// The (x,z) temperature field (climate plan): a latitude wave — 0 = coldest,
// 1 = hottest, one full cycle every kClimateCycleBlocks, warmest toward +Z —
// with the latitude warped north-south by two noise octaves (kClimateLatWarp*:
// ~1000 blocks on ~2500-block features plus ~150 on ~400) so the bands
// meander instead of running ruler-straight, plus a small wobble so band
// edges wiggle along the band. Returned unclamped; callers clamp after any
// lapse.
float ChunkGenerator::temperature_field(float x, float z) const {
    const float jz =
        climate_warp_noise.noise_2d(x * kClimateLatWarpFreq1, z * kClimateLatWarpFreq1)
            * kClimateLatWarpAmp1
        + climate_warp_noise.noise_2d((x + 5000.0f) * kClimateLatWarpFreq2,
                                      (z + 5000.0f) * kClimateLatWarpFreq2)
            * kClimateLatWarpAmp2;
    const float latitude = 0.5f + 0.4f * std::sin(
        (z + jz) * 6.2831853f / kClimateCycleBlocks);
    const float wobble = temp_noise.noise_2d(x * params.climate_temp_scale,
                                             z * params.climate_temp_scale);
    return latitude + wobble * kClimateWobbleAmp;
}

// temperature_field minus the height lapse: colder higher up, starting
// kTempLapseStart blocks above sea level.
float ChunkGenerator::temperature_at(float x, float z, float height) const {
    const float lapse = kTempLapseRate * std::max(
        0.0f, height - (params.sea_level + kTempLapseStart));
    return clamp01(temperature_field(x, z) - lapse);
}

// Raw climate value at a world point; used as the lattice corner samples
// below. Temperature is the latitude field plus the height lapse; humidity
// keeps the old warped noise field until the coast humidity lands.
float ChunkGenerator::sample_temperature_raw(float x, float z) const {
    return clamp01(temperature_field(x, z));
}

// The warped humidity noise field alone ([0,1]) — the "plus noise" term of
// the coast humidity blend.
float ChunkGenerator::humidity_noise_field(float x, float z) const {
    float wx, wz;
    warp_climate_point(x, z, wx, wz);
    return clamp01((humidity_noise.noise_2d(wx * params.climate_humidity_scale,
                                            wz * params.climate_humidity_scale) + 1.0f) * 0.5f);
}

// Raw humidity at a world point; used as the lattice corner samples below.
// Climate plan step 2: a base plus the coast share (wetter near the sea)
// plus the noise term — coasts read wetter than inland.
float ChunkGenerator::sample_humidity_raw(float x, float z) const {
    return clamp01(kCoastHumidityBase
                 + kCoastHumidityGain * coast_field(x, z)
                 + kCoastHumidityGain * (humidity_noise_field(x, z) - 0.5f));
}

// Rough land height for the coast probes: the base elevation plus the
// ~1000-block detail layer, hilliness-scaled like the real relief term —
// everything else (flow, mid/small lattices, mountains, valleys) is left
// out so the eight probes stay cheap.
float ChunkGenerator::rough_land_height(float x, float z) const {
    float sx = 0.0f, sz = 0.0f;
    warp_land_point(x, z, sx, sz);
    const float base = params.sea_level +
        (params.height_base_y +
         terrain_noise.noise_2d(sx * 0.0000833f, sz * 0.0000833f) * 500.0f -
         params.sea_level) * 0.7f;
    const float detail = terrain_noise.noise_2d(sx * 0.001f, sz * 0.001f) * 100.0f;
    return base + detail * lerp(0.25f, 1.0f, hilliness_at(sx, sz));
}

float ChunkGenerator::high_ground_cell(int32_t cell_x, int32_t cell_z) const {
    const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(cell_x)) << 32)
                       | static_cast<uint32_t>(cell_z);
    const auto it = high_cells_.find(key);
    if (it != high_cells_.end()) {
        return it->second;
    }
    const float cx = static_cast<float>(cell_x) * kCoastCellBlocks;
    const float cz = static_cast<float>(cell_z) * kCoastCellBlocks;
    const auto height_at = [&](float x, float z) {
        const float n = terrain_noise.noise_2d((x + 31000.0f) * 0.0003f,
                                               (z - 27000.0f) * 0.0003f);
        // rough height leaves mountains out; add their lift and roughness.
        return rough_land_height(x, z) - params.sea_level
             + 160.0f * smoothstep(0.15f, 0.55f, n);
    };
    static constexpr float kDirs[8][2] = {
        {1.0f, 0.0f}, {-1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, -1.0f},
        {0.707f, 0.707f}, {-0.707f, 0.707f}, {0.707f, -0.707f}, {-0.707f, -0.707f},
    };
    float highest = height_at(cx, cz);
    for (const float radius : {150.0f, 300.0f}) {
        for (const auto& d : kDirs) {
            highest = std::max(highest, height_at(cx + d[0] * radius, cz + d[1] * radius));
        }
    }
    if (high_cells_.size() >= 8192) {
        high_cells_.clear();
    }
    high_cells_.emplace(key, highest);
    return highest;
}

float ChunkGenerator::high_ground_field(float x, float z) const {
    constexpr int32_t SPACING = kCoastCellBlocks;
    const int32_t cix = lattice_base(static_cast<int32_t>(std::floor(x)), SPACING);
    const int32_t ciz = lattice_base(static_cast<int32_t>(std::floor(z)), SPACING);
    const float fx = (x - static_cast<float>(cix)) / static_cast<float>(SPACING);
    const float fz = (z - static_cast<float>(ciz)) / static_cast<float>(SPACING);
    const int32_t ix = cix / SPACING, iz = ciz / SPACING;
    return lerp(lerp(high_ground_cell(ix, iz), high_ground_cell(ix + 1, iz), fx),
                lerp(high_ground_cell(ix, iz + 1), high_ground_cell(ix + 1, iz + 1), fx), fz);
}

// Coast share at one 64-block grid node: the fraction of eight probes —
// four directions at kCoastProbeNear and kCoastProbeFar blocks — whose
// rough height sits below sea level.
float ChunkGenerator::coast_at_cell(int32_t cell_x, int32_t cell_z) const {
    const float cx = static_cast<float>(cell_x) * kCoastCellBlocks;
    const float cz = static_cast<float>(cell_z) * kCoastCellBlocks;
    static constexpr int32_t kOffsets[8][2] = {
        {kCoastProbeNear, 0}, {-kCoastProbeNear, 0},
        {0, kCoastProbeNear}, {0, -kCoastProbeNear},
        {kCoastProbeFar, 0}, {-kCoastProbeFar, 0},
        {0, kCoastProbeFar}, {0, -kCoastProbeFar},
    };
    int32_t below = 0;
    for (const auto& o : kOffsets) {
        if (rough_land_height(cx + o[0], cz + o[1]) < params.sea_level) {
            ++below;
        }
    }
    return static_cast<float>(below) * 0.125f;
}

float ChunkGenerator::coast_cell_cached(int32_t cell_x, int32_t cell_z) const {
    const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(cell_x)) << 32)
                       | static_cast<uint32_t>(cell_z);
    const auto it = coast_cells_.find(key);
    if (it != coast_cells_.end()) {
        return it->second;
    }
    if (coast_cells_.size() >= 8192) {
        coast_cells_.clear();
    }
    const float v = coast_at_cell(cell_x, cell_z);
    coast_cells_.emplace(key, v);
    return v;
}

// 3x3 box blur over the raw coast cells — see the declaration for why the
// unblurred eighth-steps punch biome-scale holes in the humidity field.
float ChunkGenerator::coast_cell_blurred(int32_t cell_x, int32_t cell_z) const {
    float sum = 0.0f;
    for (int32_t dz = -1; dz <= 1; ++dz) {
        for (int32_t dx = -1; dx <= 1; ++dx) {
            sum += coast_cell_cached(cell_x + dx, cell_z + dz);
        }
    }
    return sum * (1.0f / 9.0f);
}

// Bilinear coast field on the 64-block grid, same lattice idiom as the
// climate samplers: node values come from coast_cell_blurred, so every
// consumer reads identical values.
float ChunkGenerator::coast_field(float x, float z) const {
    constexpr int32_t SPACING = kCoastCellBlocks;
    const int32_t cix = lattice_base(static_cast<int32_t>(std::floor(x)), SPACING);
    const int32_t ciz = lattice_base(static_cast<int32_t>(std::floor(z)), SPACING);
    const float fx = (x - static_cast<float>(cix)) / static_cast<float>(SPACING);
    const float fz = (z - static_cast<float>(ciz)) / static_cast<float>(SPACING);
    const float v00 = coast_cell_blurred(cix / SPACING, ciz / SPACING);
    const float v10 = coast_cell_blurred(cix / SPACING + 1, ciz / SPACING);
    const float v01 = coast_cell_blurred(cix / SPACING, ciz / SPACING + 1);
    const float v11 = coast_cell_blurred(cix / SPACING + 1, ciz / SPACING + 1);
    return lerp(lerp(v00, v10, fx), lerp(v01, v11, fx), fz);
}

// The climate fields are sampled on a 4-block world-aligned lattice (one
// evaluation per 4 blocks) and bilinearly interpolated between nodes, so
// every chunk reads the same global lattice nodes (no seams) and biome
// borders follow piecewise-linear contours.
float ChunkGenerator::sample_temperature(float x, float z) const {
    constexpr int32_t SPACING = 4;
    const int32_t cix = lattice_base(static_cast<int32_t>(std::floor(x)), SPACING);
    const int32_t ciz = lattice_base(static_cast<int32_t>(std::floor(z)), SPACING);
    const float fx = (x - static_cast<float>(cix)) / static_cast<float>(SPACING);
    const float fz = (z - static_cast<float>(ciz)) / static_cast<float>(SPACING);
    const float x0 = static_cast<float>(cix),        x1 = static_cast<float>(cix + SPACING);
    const float z0 = static_cast<float>(ciz),        z1 = static_cast<float>(ciz + SPACING);
    const float v00 = sample_temperature_raw(x0, z0), v10 = sample_temperature_raw(x1, z0);
    const float v01 = sample_temperature_raw(x0, z1), v11 = sample_temperature_raw(x1, z1);
    return lerp(lerp(v00, v10, fx), lerp(v01, v11, fx), fz);
}

float ChunkGenerator::sample_humidity(float x, float z) const {
    constexpr int32_t SPACING = 4;
    const int32_t cix = lattice_base(static_cast<int32_t>(std::floor(x)), SPACING);
    const int32_t ciz = lattice_base(static_cast<int32_t>(std::floor(z)), SPACING);
    const float fx = (x - static_cast<float>(cix)) / static_cast<float>(SPACING);
    const float fz = (z - static_cast<float>(ciz)) / static_cast<float>(SPACING);
    const float x0 = static_cast<float>(cix),        x1 = static_cast<float>(cix + SPACING);
    const float z0 = static_cast<float>(ciz),        z1 = static_cast<float>(ciz + SPACING);
    const float v00 = sample_humidity_raw(x0, z0), v10 = sample_humidity_raw(x1, z0);
    const float v01 = sample_humidity_raw(x0, z1), v11 = sample_humidity_raw(x1, z1);
    return lerp(lerp(v00, v10, fx), lerp(v01, v11, fx), fz);
}

void ChunkGenerator::sample_climate_raw(float x, float z, float height,
                                        float& out_temperature,
                                        float& out_humidity) const {
    // Temperature: the latitude field at this point minus the lapse for the
    // column's height — no domain warp, the bands run east to west.
    const float lapse = kTempLapseRate * std::max(
        0.0f, height - (params.sea_level + kTempLapseStart));
    out_temperature = clamp01(temperature_field(x, z) - lapse);
    // Humidity: the coast blend, unchanged until the biomes read it.
    out_humidity = sample_humidity_raw(x, z);
}

BiomeType ChunkGenerator::land_biome_from_grid(float temperature, float humidity) const {
    const int ti = temperature <= biome_config.temp_cold_max ? 0
                 : temperature >= biome_config.temp_hot_min ? 2 : 1;
    const int hi = humidity <= biome_config.hum_dry_max ? 0
                 : humidity >= biome_config.hum_humid_min ? 2 : 1;
    return kLandBiomeGrid[ti][hi];
}

BiomeType ChunkGenerator::biome_from_climate(float temperature, float humidity, float /*cont*/) const {
    // Land-biome selection: the 3x3 temperature x humidity grid. Ocean
    // never appears here — ocean biomes are the final below-sea stage in
    // sample_column_from_land, after this land biome has shaped the
    // terrain. cont is sampled and carried (real value, from the 12000-
    // block base layer) so selection can later compare against each
    // biome's preferred_continentalness.
    // NOTE: generation no longer selects biomes from climate — the land
    // biome comes from hilliness (land_biome_for_hilliness). This grid
    // remains for the debug accessor and its tests only.
    return land_biome_from_grid(temperature, humidity);
}

} // namespace VoxelEngine
