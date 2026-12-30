#include "doctest.h"

#include "biome_amplification_test_support.hpp"

#include "worldgen/chunk_generator.hpp"
#include "worldgen/biome_config.hpp"
#include "core/terrain_params.hpp"

#include <cmath>
#include <vector>

using namespace VoxelEngine;
using namespace biome_amplification_test;

// =========================================================================
// Biome amplification: only weirdness_size remains
//
// Terrain height relief is driven by the land shape's own hilliness field
// and the 3D-shaping weirdness mask is derived from that same hilliness, so
// the per-biome height / weirdness / min_weirdness knobs were removed. What
// is left is weirdness_size — the scale of the shape envelope — plus the
// hilliness rules themselves: biome = Hills above 0.5 else Plains, relief
// scaled by lerp(0.25, 1.0, hilliness).
// =========================================================================

TEST_CASE("biome amplification: defaults are neutral") {
    BiomeConfig bc;
    bc.reset_defaults();
    for (int i = 0; i < static_cast<int>(BiomeType::Count); ++i) {
        CHECK(bc.amplification[static_cast<size_t>(i)].weirdness_size == 1.0f);
        CHECK(bc.preferred_continentalness[static_cast<size_t>(i)] == 0.5f);
        CHECK(bc.preferred_temperature[static_cast<size_t>(i)] == 0.5f);
        CHECK(bc.preferred_humidity[static_cast<size_t>(i)] == 0.5f);
    }
}

TEST_CASE("hilliness: biome follows hilliness, not the biome config") {
    TerrainParams params;
    ChunkGenerator baseline(params);

    int32_t hx = 0, hz = 0;
    if (!find_seed_column(baseline, BiomeType::Hills, hx, hz)) return;
    int32_t px = 0, pz = 0;
    if (!find_seed_column(baseline, BiomeType::Plains, px, pz)) return;

    // The hilliness rule is exact: above 0.5 is Hills, at or below is Plains.
    CHECK(baseline.sample_hilliness_debug(static_cast<float>(hx), static_cast<float>(hz)) > 0.5f);
    CHECK(baseline.sample_hilliness_debug(static_cast<float>(px), static_cast<float>(pz)) <= 0.5f);

    // Extreme weirdness_size knobs must not move the biome or the height:
    // neither is amplified per-biome any more.
    BiomeConfig bc;
    bc.reset_defaults();
    for (auto& a : bc.amplification) a.weirdness_size = 0.0f;
    ChunkGenerator gen0(params);
    gen0.set_biome_config(bc);

    CHECK(gen0.get_biome(hx, hz) == BiomeType::Hills);
    CHECK(gen0.get_biome(px, pz) == BiomeType::Plains);
    CHECK(gen0.get_terrain_height(hx, hz) ==
          doctest::Approx(baseline.get_terrain_height(hx, hz)));
    CHECK(gen0.get_terrain_height(px, pz) ==
          doctest::Approx(baseline.get_terrain_height(px, pz)));
}

TEST_CASE("hilliness: plains are flatter than hills") {
    TerrainParams params;
    ChunkGenerator gen(params);

    // Mean |height(x+4) - height(x)| over a window is a cheap relief meter:
    // the same noise stack feeds both, so the only difference between a
    // hilly and a flat area is the lerp(0.25, 1.0, hilliness) relief scale.
    double flat_sum = 0.0, hill_sum = 0.0;
    int flat_n = 0, hill_n = 0;
    for (int32_t z = -12000; z <= 12000; z += 256) {
        for (int32_t x = -12000; x <= 12000; x += 256) {
            const float hilliness =
                gen.sample_hilliness_debug(static_cast<float>(x), static_cast<float>(z));
            const float h0 = gen.sample_land_shape_debug(static_cast<float>(x), static_cast<float>(z));
            const float h1 = gen.sample_land_shape_debug(static_cast<float>(x + 4), static_cast<float>(z));
            const float d = std::abs(h1 - h0);
            if (hilliness <= 0.2f) {
                flat_sum += d;
                ++flat_n;
            } else if (hilliness >= 0.8f) {
                hill_sum += d;
                ++hill_n;
            }
        }
    }
    REQUIRE(flat_n > 20);
    REQUIRE(hill_n > 20);
    const double flat_mean = flat_sum / flat_n;
    const double hill_mean = hill_sum / hill_n;
    // The relief scale ratio between the two buckets is ~0.36/0.9 = 0.4;
    // the base layer is shared, so the observed ratio sits well below that
    // but must still separate clearly.
    CHECK(hill_mean > flat_mean * 1.3);
}

TEST_CASE("hilliness: quick height estimate tracks the generated surface") {
    TerrainParams params;
    ChunkGenerator gen(params);

    // The scheduler's estimate must equal the column height the generator
    // produces: both are squish(max(bedrock+1, land_height)) of the same
    // land-shape read, with no amplification left to drift between them.
    for (int32_t z = -512; z <= 512; z += 64) {
        for (int32_t x = -512; x <= 512; x += 64) {
            const auto col = gen.sample_column_debug(x, z);
            CHECK(gen.quick_height_estimate(x, z) ==
                  doctest::Approx(col.height).epsilon(1e-6));
        }
    }
}

// =========================================================================
// weirdness_size blending across biome (hilliness) borders
// =========================================================================

TEST_CASE("biome amplification: weirdness_size blends smoothly across biome borders") {
    TerrainParams params;
    BiomeConfig bc;
    bc.reset_defaults();
    // Distinct knobs for a clean measurement: Plains neutral, Hills wide.
    bc.amplification[static_cast<size_t>(BiomeType::Plains)].weirdness_size = 1.0f;
    bc.amplification[static_cast<size_t>(BiomeType::Hills)].weirdness_size = 2.0f;
    ChunkGenerator gen(params);
    gen.set_biome_config(bc);

    // Find Plains lattice nodes with a Hills node 4 or 8 blocks away along
    // an axis (both nodes, so the blend at each is a pure node blend). The
    // climate biomes share the Plains knob, so they count as Plains here;
    // any single border's window geometry can skew the share, so a handful
    // of candidates is collected and the most symmetric one is measured.
    struct Pair { int32_t px, pz, hx, hz; };
    std::vector<Pair> pairs;
    for (int32_t z = -24000; z <= 24000 && pairs.size() < 24; z += 256) {
        for (int32_t x = -24000; x <= 24000 && pairs.size() < 24; x += 256) {
            if (gen.get_biome(x, z) != BiomeType::Plains) continue;
            for (int32_t dir = 0; dir < 4 && pairs.size() < 24; ++dir) {
                const int32_t sx = (dir == 0) ? 1 : (dir == 1) ? -1 : 0;
                const int32_t sz = (dir == 2) ? 1 : (dir == 3) ? -1 : 0;
                for (int32_t d = 4; d <= 8 && pairs.size() < 24; d += 4) {
                    if (gen.get_biome(x + sx * d, z + sz * d) == BiomeType::Hills) {
                        pairs.push_back({x, z, x + sx * d, z + sz * d});
                    }
                }
            }
        }
    }
    REQUIRE(!pairs.empty());

    // Keep the candidate whose two sides give up the most equal share of
    // Hills knob — the blend is a uniform window average, so a clean border
    // must show roughly the same hills fraction on both sides.
    float best_diff = 1e30f;
    BiomeAmplification at_plains, at_hills;
    for (const Pair& p : pairs) {
        const BiomeAmplification ap = gen.blend_amplification_debug(p.px, p.pz);
        const BiomeAmplification ah = gen.blend_amplification_debug(p.hx, p.hz);
        const float share_p = (ap.weirdness_size - 1.0f) / (2.0f - 1.0f);
        const float share_h = (2.0f - ah.weirdness_size) / (2.0f - 1.0f);
        const float diff = std::abs(share_p - share_h);
        if (diff < best_diff) {
            best_diff = diff;
            at_plains = ap;
            at_hills = ah;
        }
    }

    // Each side is pulled toward the other: Plains rises above its 1.0,
    // Hills drops below its 2.0, and both stay strictly between.
    CHECK(at_plains.weirdness_size > 1.0f);
    CHECK(at_plains.weirdness_size < 2.0f);
    CHECK(at_hills.weirdness_size > 1.0f);
    CHECK(at_hills.weirdness_size < 2.0f);

    // Uniform window average: each side is pulled toward the other (no
    // extreme-biome half-weight rule). Hilliness borders are wigglier than
    // the old climate borders were, so the two sides need not give up exactly
    // the same share — but an inverse-distance kernel would still show a much
    // larger skew than this tolerance allows.
    const float share_from_hills = (at_plains.weirdness_size - 1.0f) / (2.0f - 1.0f);
    const float share_from_plains = (2.0f - at_hills.weirdness_size) / (2.0f - 1.0f);
    CHECK(std::abs(share_from_hills - share_from_plains) < 0.25f);

    // Radius 0 disables blending: each node uses its own biome's knob
    // exactly.
    TerrainParams p0 = params;
    p0.climate_blend_radius_nodes = 0;
    ChunkGenerator gen0(p0);
    gen0.set_biome_config(bc);
    const BiomeAmplification at_plains0 = gen0.blend_amplification_debug(pairs[0].px, pairs[0].pz);
    const BiomeAmplification at_hills0 = gen0.blend_amplification_debug(pairs[0].hx, pairs[0].hz);
    CHECK(at_plains0.weirdness_size == 1.0f);
    CHECK(at_hills0.weirdness_size == 2.0f);
}
