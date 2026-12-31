#include "doctest.h"
#include "worldgen/chunk_generator.hpp"
#include "core/terrain_params.hpp"
#include <cmath>
#include <vector>

using namespace VoxelEngine;

// =========================================================================
// Temperature / humidity climate samplers
//
// Samplers read low-frequency 2D simplex fields (one feature per
// ~1/scale blocks, ~8000 at the default scale) mapped to [0,1], sampled on
// a 4-block lattice with bilinear interpolation. These tests pin the
// sampler contract: bounded, non-flat, small per-block change,
// deterministic per seed.
// =========================================================================

TEST_CASE("climate noise: samplers stay in [0,1]") {
    TerrainParams params;
    ChunkGenerator gen(params);

    for (int32_t z = -20000; z <= 20000; z += 500) {
        for (int32_t x = -20000; x <= 20000; x += 500) {
            const float t = gen.sample_temperature_debug(static_cast<float>(x), static_cast<float>(z));
            const float h = gen.sample_humidity_debug(static_cast<float>(x), static_cast<float>(z));
            CHECK(t >= 0.0f);
            CHECK(t <= 1.0f);
            CHECK(h >= 0.0f);
            CHECK(h <= 1.0f);
        }
    }
}

TEST_CASE("climate noise: fields are not flat and vary at ~8000-block scale") {
    TerrainParams params;
    ChunkGenerator gen(params);

    // Step 1000 blocks (input step 0.125 at default scale) so samples sit
    // inside noise lattice cells instead of on lattice nodes (nodes read
    // exactly 0.0 -> 0.5). Temperature is a latitude field, so it is swept
    // along z; humidity is still the warped noise field, swept along x.
    float t_min = 1.0f, t_max = 0.0f, h_min = 1.0f, h_max = 0.0f;
    for (int32_t d = -16000; d <= 16000; d += 1000) {
        const float t = gen.sample_temperature_debug(0.0f, static_cast<float>(d));
        const float h = gen.sample_humidity_debug(static_cast<float>(d), 0.0f);
        t_min = std::min(t_min, t); t_max = std::max(t_max, t);
        h_min = std::min(h_min, h); h_max = std::max(h_max, h);
    }
    // The latitude sweep must span real climate range.
    CHECK(t_max - t_min > 0.1f);
    CHECK(h_max - h_min > 0.1f);

    // Low frequency: adjacent 1-block samples are nearly equal.
    float max_delta_t = 0.0f, max_delta_h = 0.0f;
    for (int32_t x = -4000; x <= 4000; x += 100) {
        const float t0 = gen.sample_temperature_debug(static_cast<float>(x), 0.0f);
        const float t1 = gen.sample_temperature_debug(static_cast<float>(x + 1), 0.0f);
        const float h0 = gen.sample_humidity_debug(0.0f, static_cast<float>(x));
        const float h1 = gen.sample_humidity_debug(0.0f, static_cast<float>(x + 1));
        max_delta_t = std::max(max_delta_t, std::abs(t1 - t0));
        max_delta_h = std::max(max_delta_h, std::abs(h1 - h0));
    }
    CHECK(max_delta_t < 0.01f);
    CHECK(max_delta_h < 0.01f);
}

TEST_CASE("climate noise: fields are sampled on a 4-block lattice") {
    TerrainParams params;
    ChunkGenerator gen(params);

    // Pick a cell whose corner is an exact 4-block lattice node.
    constexpr float NX = 1236.0f, NZ = -4588.0f;
    const float c00 = gen.sample_temperature_debug(NX, NZ);
    const float c10 = gen.sample_temperature_debug(NX + 4.0f, NZ);
    const float c01 = gen.sample_temperature_debug(NX, NZ + 4.0f);
    const float c11 = gen.sample_temperature_debug(NX + 4.0f, NZ + 4.0f);

    // Bilinear interpolation: the cell midpoint equals the mean of the four
    // corners, and the per-block change along an edge is constant.
    const float mid = gen.sample_temperature_debug(NX + 2.0f, NZ + 2.0f);
    CHECK(std::abs(mid - (c00 + c10 + c01 + c11) * 0.25f) < 1e-5f);

    const float d0 = gen.sample_temperature_debug(NX + 1.0f, NZ) - c00;
    const float d1 = gen.sample_temperature_debug(NX + 2.0f, NZ) - gen.sample_temperature_debug(NX + 1.0f, NZ);
    const float d2 = gen.sample_temperature_debug(NX + 3.0f, NZ) - gen.sample_temperature_debug(NX + 2.0f, NZ);
    const float d3 = c10 - gen.sample_temperature_debug(NX + 3.0f, NZ);
    CHECK(std::abs(d0 - d1) < 1e-5f);
    CHECK(std::abs(d1 - d2) < 1e-5f);
    CHECK(std::abs(d2 - d3) < 1e-5f);

    // Same structure for humidity.
    const float h00 = gen.sample_humidity_debug(NX, NZ);
    const float h10 = gen.sample_humidity_debug(NX + 4.0f, NZ);
    const float h01 = gen.sample_humidity_debug(NX, NZ + 4.0f);
    const float h11 = gen.sample_humidity_debug(NX + 4.0f, NZ + 4.0f);
    const float hmid = gen.sample_humidity_debug(NX + 2.0f, NZ + 2.0f);
    CHECK(std::abs(hmid - (h00 + h10 + h01 + h11) * 0.25f) < 1e-5f);
}

TEST_CASE("climate noise: chunk-cached lattice matches the per-call samplers") {
    TerrainParams params;
    ChunkGenerator gen(params);

    // generate_chunk reads the land shape and the amplification blend from
    // per-chunk lattices; one-off queries (height estimation, /locatebiome,
    // tools) read the per-call samplers. Both must agree exactly at every
    // column of a chunk.
    const int32_t cx = 7, cz = -11;
    const int32_t wx0 = cx * CHUNK_WIDTH, wz0 = cz * CHUNK_DEPTH;
    for (int32_t x = 0; x < CHUNK_WIDTH; x += 3) {
        for (int32_t z = 0; z < CHUNK_DEPTH; z += 3) {
            const int32_t wx = wx0 + x, wz = wz0 + z;
            // Same guarantee for the amplification blend: the chunk-cached
            // blend lattice (generate_chunk's path, separable prefix sums)
            // and the per-call sampler (direct window sum) read the same node
            // values, so they agree to within float rounding (~1e-12 on the
            // knobs) — generation is entirely lattice-based, so no border can
            // step from this.
            const BiomeAmplification lat = gen.blend_amplification_lattice_debug(cx, cz, wx, wz);
            const BiomeAmplification dir = gen.blend_amplification_debug(wx, wz);
            CHECK(std::abs(lat.weirdness_size - dir.weirdness_size) < 1e-4f);
            // Same guarantee for the macro land height and hilliness:
            // generate_chunk reads them from a per-chunk lattice now (81
            // nodes), the per-call sampler from its own 4-corner evaluation —
            // must be bit-identical.
            CHECK(gen.sample_land_shape_lattice_debug(cx, cz, wx, wz) ==
                  gen.sample_land_shape_debug(static_cast<float>(wx), static_cast<float>(wz)));
            CHECK(gen.sample_hilliness_lattice_debug(cx, cz, wx, wz) ==
                  gen.sample_hilliness_debug(static_cast<float>(wx), static_cast<float>(wz)));
        }
    }
}

TEST_CASE("climate noise: temperature follows latitude bands, wobbling at the edges") {
    TerrainParams params;
    ChunkGenerator gen(params);

    // Mild at the origin, hottest 5000 blocks south (+Z), coldest 5000 north.
    const float t_origin = gen.sample_temperature_debug(0.0f, 0.0f);
    const float t_south = gen.sample_temperature_debug(0.0f, 5000.0f);
    const float t_north = gen.sample_temperature_debug(0.0f, -5000.0f);
    CHECK(t_south > t_origin);
    CHECK(t_origin > t_north);
    CHECK(t_south > 0.8f);
    CHECK(t_north < 0.2f);

    // Bands run east to west: at a fixed latitude the value barely moves
    // along x — only the wobble does.
    for (const float z : {-8000.0f, -2000.0f, 3000.0f, 7000.0f}) {
        const float t_west = gen.sample_temperature_debug(-9000.0f, z);
        const float t_east = gen.sample_temperature_debug(9000.0f, z);
        CHECK(std::abs(t_east - t_west) < 0.15f);
    }

    // Height lapse: the same column reads colder with altitude. At
    // (100, 100) the field sits near 0.5, so a 250-block rise above the
    // lapse start (sea + 60) drops it by ~(250-60)*0.0012 = 0.228.
    const float low = gen.sample_temperature_at_debug(100.0f, 100.0f,
                                                    params.sea_level);
    const float high = gen.sample_temperature_at_debug(
        100.0f, 100.0f, params.sea_level + 250.0f);
    CHECK(low > high);
    CHECK(low - high > 0.15f);
}

TEST_CASE("climate noise: biome borders follow the latitude bands") {
    TerrainParams params;
    ChunkGenerator gen(params);

    // biome_from_climate is Plains inside the neutral-temperature band and
    // Hills outside it (the grid rows are humidity-independent), so its
    // borders are contours of the temperature field: east-west lines whose
    // z-position wobbles with x. Track the band's south edge — the first
    // non-Plains z above 0 — along a row of x positions.
    auto biome = [&](float x, float z) {
        return gen.biome_from_climate_debug(
            gen.sample_temperature_debug(x, z),
            gen.sample_humidity_debug(x, z), 0.5f);
    };
    std::vector<float> edges;
    for (float x = -8000.0f; x <= 8000.0f; x += 250.0f) {
        float edge = -1.0f;
        for (float z = 4.0f; z <= 2400.0f; z += 4.0f) {
            if (biome(x, z) != BiomeType::Plains) {
                edge = z;
                break;
            }
        }
        if (edge > 0.0f) edges.push_back(edge);
    }
    CHECK(edges.size() > 40);
    float e_min = edges.front(), e_max = edges.front();
    for (const float e : edges) {
        e_min = std::min(e_min, e);
        e_max = std::max(e_max, e);
    }
    // The wobble moves the edge by hundreds of blocks along its length —
    // a straight latitude line would give e_max - e_min near zero.
    CHECK(e_max - e_min > 40.0f);
}

TEST_CASE("climate grid: temperate band maps to Plains, extremes to Hills") {
    TerrainParams params;
    ChunkGenerator gen(params);

    // Boundaries: 0.43 / 0.57 split cold/neutral/hot (and dry/neutral/humid).
    const float t_neutral = 0.5f;

    // Cold and hot bands stay Hills regardless of humidity.
    CHECK(gen.biome_from_climate_debug(0.20f, 0.5f, 0.5f) == BiomeType::Hills);
    CHECK(gen.biome_from_climate_debug(0.20f, 0.9f, 0.5f) == BiomeType::Hills);
    CHECK(gen.biome_from_climate_debug(0.80f, 0.1f, 0.5f) == BiomeType::Hills);
    CHECK(gen.biome_from_climate_debug(0.80f, 0.9f, 0.5f) == BiomeType::Hills);

    // Neutral-temperature band is Plains at any humidity.
    CHECK(gen.biome_from_climate_debug(t_neutral, 0.2f, 0.5f) == BiomeType::Plains);
    CHECK(gen.biome_from_climate_debug(t_neutral, 0.5f, 0.5f) == BiomeType::Plains);
    CHECK(gen.biome_from_climate_debug(t_neutral, 0.8f, 0.5f) == BiomeType::Plains);

    // Exact threshold edges: <= cold_max is cold, < hot_min is neutral.
    CHECK(gen.biome_from_climate_debug(0.43f, 0.5f, 0.5f) == BiomeType::Hills);
    CHECK(gen.biome_from_climate_debug(0.569f, 0.5f, 0.5f) == BiomeType::Plains);
    CHECK(gen.biome_from_climate_debug(0.57f, 0.5f, 0.5f) == BiomeType::Hills);
}

TEST_CASE("climate grid: sample_column routes through hilliness, and Plains/Hills appear in the world") {
    TerrainParams params;
    ChunkGenerator gen(params);

    // For land columns, sample_column's biome must equal the land rule:
    // Mountains above the mountain-mask threshold (split into SnowyPeaks /
    // AridPeaks / Mountains by climate), then the climate plan's cold pair
    // under the snow temperature (Taiga when humidity passes its minimum,
    // else SnowyPlains), then Desert above the arid mask's 0.5, else Hills
    // above 0.5 hilliness, Plains below; ocean stays height-decided.
    for (int32_t z = -4000; z <= 4000; z += 250) {
        for (int32_t x = -4000; x <= 4000; x += 250) {
            const auto col = gen.sample_column_debug(x, z);
            if (col.biome == BiomeType::Ocean) {
                CHECK(col.height < params.sea_level);
                continue;
            }
            CHECK(col.height >= params.sea_level);
            const BiomeType expected =
                (col.mountain > 0.15f && col.height > params.sea_level + 180.0f)
                    ? (col.temperature < 0.22f
                           ? BiomeType::SnowyPeaks
                           : (col.arid > 0.5f ? BiomeType::AridPeaks
                                              : BiomeType::Mountains))
                    : (col.temperature < 0.22f
                           ? (col.humidity > 0.45f ? BiomeType::Taiga
                                                  : BiomeType::SnowyPlains)
                           : (col.arid > 0.5f
                                  ? BiomeType::Desert
                                  : (col.hilliness > 0.5f ? BiomeType::Hills
                                                          : BiomeType::Plains)));
            CHECK(col.biome == expected);
        }
    }

    // Plains and Hills both actually occur as land biomes (in mild climate —
    // the cold bands are all snow biomes now).
    bool found_plains = false, found_hills = false;
    for (int32_t z = -24000; z <= 24000 && !(found_plains && found_hills); z += 500) {
        for (int32_t x = -24000; x <= 24000 && !(found_plains && found_hills); x += 500) {
            const float hilliness =
                gen.sample_hilliness_debug(static_cast<float>(x), static_cast<float>(z));
            if (!found_plains && hilliness <= 0.5f) {
                const auto col = gen.sample_column_debug(x, z);
                // The lapse-free temperature is the biome rule's input:
                // under the snow threshold the column is a snow biome, not
                // Plains.
                if (col.temperature >= 0.22f &&
                    col.biome != BiomeType::Ocean && col.biome != BiomeType::Mountains &&
                    col.biome != BiomeType::Desert &&
                    col.biome != BiomeType::AridPeaks &&
                    col.biome != BiomeType::SnowyPeaks) {
                    CHECK(col.biome == BiomeType::Plains);
                    found_plains = true;
                }
            }
            if (!found_hills && hilliness > 0.5f) {
                const auto col = gen.sample_column_debug(x, z);
                if (col.temperature >= 0.22f &&
                    col.biome != BiomeType::Ocean && col.biome != BiomeType::Mountains &&
                    col.biome != BiomeType::Desert &&
                    col.biome != BiomeType::AridPeaks &&
                    col.biome != BiomeType::SnowyPeaks) {
                    CHECK(col.biome == BiomeType::Hills);
                    found_hills = true;
                }
            }
        }
    }
    CHECK(found_plains);
    CHECK(found_hills);
}

TEST_CASE("climate noise: deterministic per seed, differs across seeds") {
    TerrainParams params;
    ChunkGenerator gen(params);

    const float t = gen.sample_temperature_debug(1234.0f, -5678.0f);
    const float h = gen.sample_humidity_debug(1234.0f, -5678.0f);

    // Same seed reproduces the same field.
    ChunkGenerator gen2(params);
    CHECK(gen2.sample_temperature_debug(1234.0f, -5678.0f) == t);
    CHECK(gen2.sample_humidity_debug(1234.0f, -5678.0f) == h);

    // Different seed changes the field.
    TerrainParams other = params;
    other.seed = params.seed + 1;
    ChunkGenerator gen3(other);
    CHECK(gen3.sample_temperature_debug(1234.0f, -5678.0f) != t);
    CHECK(gen3.sample_humidity_debug(1234.0f, -5678.0f) != h);
}
// =========================================================================
// Continentalness: the 12000-block base layer, normalized to [0,1]
// =========================================================================

TEST_CASE("continentalness: bounded, non-flat, smooth, deterministic") {
    TerrainParams params;
    ChunkGenerator gen(params);

    float lo = 1e9f, hi = -1e9f;
    for (int32_t z = -24000; z <= 24000; z += 2000) {
        for (int32_t x = -24000; x <= 24000; x += 2000) {
            const float c = gen.sample_continentalness_debug(static_cast<float>(x),
                                                             static_cast<float>(z));
            CHECK(c >= 0.0f);
            CHECK(c <= 1.0f);
            lo = std::min(lo, c);
            hi = std::max(hi, c);
        }
    }
    // Not the flat 0.5 stub: continents vs basins differ meaningfully.
    CHECK(hi - lo > 0.2f);

    // 12000-block feature scale: a 64-block step barely moves the value.
    for (int32_t z = -8000; z <= 8000; z += 4000) {
        for (int32_t x = -8000; x <= 8000; x += 4000) {
            const float c = gen.sample_continentalness_debug(static_cast<float>(x),
                                                             static_cast<float>(z));
            const float c2 = gen.sample_continentalness_debug(static_cast<float>(x + 64),
                                                              static_cast<float>(z + 64));
            CHECK(std::abs(c - c2) < 0.1f);
        }
    }

    // Deterministic per seed; differs across seeds.
    ChunkGenerator gen2(params);
    CHECK(gen2.sample_continentalness_debug(1234.0f, -5678.0f) ==
          gen.sample_continentalness_debug(1234.0f, -5678.0f));
    TerrainParams other = params;
    other.seed = params.seed + 1;
    ChunkGenerator gen3(other);
    CHECK(gen3.sample_continentalness_debug(1234.0f, -5678.0f) !=
          gen.sample_continentalness_debug(1234.0f, -5678.0f));
}
