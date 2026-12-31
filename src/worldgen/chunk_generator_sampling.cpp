// The generator's land sampling layer: the macro land shape with its two
// relief lattices, the weirdness mask, the amplification blend that
// carries a column between two biomes' knobs, and the quick height estimate the
// scheduler cross-checks against. The climate samplers live in
// chunk_generator_climate.cpp. The per-cell density read that runs inside
// the generation loop stays inline in worldgen/chunk_generator.hpp so that
// loop can still inline it. Construction, the parameter accessors and the
// debug forwarders live in chunk_generator_sampling_setup.cpp.

#include "worldgen/chunk_generator.hpp"

#include <cstring>

namespace VoxelEngine {

BiomeType ChunkGenerator::land_biome_for_hilliness(float hilliness) {
    return hilliness > 0.5f ? BiomeType::Hills : BiomeType::Plains;
}

// Mountains needs the mask AND the elevation: mask > kMountainBiomeMinMask
// keeps tall regular hills out (they sit outside every mountain region),
// height > sea_level + kMountainBiomeMinHeight drops the valleys and low
// pockets inside a region that would otherwise read as plains. Mountain
// columns then split by climate: SnowyPeaks where the cold pair's
// temperature applies, AridPeaks where the unfaded arid mask is hot,
// Mountains otherwise. Desert sits between: arid is the raw hot mask
// with no mountain or sea fades, so desert climate is not carved out
// by range proximity — a bare > kDesertBiomeMin read is enough here.
BiomeType ChunkGenerator::land_biome_at(float hilliness, float mountain,
                                        float height, float sea_level,
                                        float arid, float temperature,
                                        float humidity) {
    if (mountain > kMountainBiomeMinMask &&
        height > sea_level + kMountainBiomeMinHeight) {
        if (temperature < kSnowTempMax) {
            return BiomeType::SnowyPeaks;
        }
        if (arid > kDesertBiomeMin) {
            return BiomeType::AridPeaks;
        }
        return BiomeType::Mountains;
    }
    // Climate plan: the cold pair comes before desert — under kSnowTempMax
    // the humidity split picks Taiga (wet) over SnowyPlains (dry).
    if (temperature < kSnowTempMax) {
        return humidity > kTaigaHumidMin ? BiomeType::Taiga
                                         : BiomeType::SnowyPlains;
    }
    if (arid > kDesertBiomeMin) {
        return BiomeType::Desert;
    }
    return land_biome_for_hilliness(hilliness);
}

// Domain warp for the land fields: displace the sample point with a
// low-frequency noise field before reading the terrain, so contour lines and
// ridges flow instead of reading as isotropic noise blobs. Two warp octaves,
// the second offset by the first (recursive warping); x/z warped by different
// amplitudes (anisotropic) so landforms get a directional grain. Amplitudes
// are in blocks (~500-block warp field wavelength).
void ChunkGenerator::warp_land_point(float x, float z, float& out_x, float& out_z) const {
    const float wx1 = terrain_noise.noise_2d(x * 0.002f, z * 0.002f) * params.macro_warp_amp_x1;
    const float wz1 = terrain_noise.noise_2d((x + 5000.0f) * 0.002f, (z + 5000.0f) * 0.002f) * params.macro_warp_amp_z1;
    const float wx2 = terrain_noise.noise_2d((x + wx1) * 0.0018f, (z + wz1) * 0.0018f) * params.macro_warp_amp_x2;
    const float wz2 = terrain_noise.noise_2d((x + wx1 + 5000.0f) * 0.0018f, (z + wz1 + 5000.0f) * 0.0018f) * params.macro_warp_amp_z2;
    out_x = x + wx1 + wx2;
    out_z = z + wz1 + wz2;
}

// Hilliness in [0,1] at an already-warped land point. One very broad noise
// (~2000-block features) decides where land is hilly at all; the smoothstep
// keeps most of the world near the plains end. It scales ONLY the relief
// below — the base height is hilliness-independent — so low-hilliness areas
// flatten smoothly instead of stepping down to a plain.
float ChunkGenerator::hilliness_at(float sx, float sz) const {
    const float n = terrain_noise.noise_2d((sx + 9000.0f) * 0.0005f,
                                           (sz - 9000.0f) * 0.0005f);
    const float t = clamp01((n + 0.2f) / 0.5f);
    return t * t * (3.0f - 2.0f * t);
}

// Per-lattice-node land evaluation: one warp feeds both output channels.
// The height stack is split into a BASE (how high the land sits: the broad
// ~12000-block elevation, damped toward sea level) and a RELIEF (how bumpy:
// ~1000-block detail, ridged flow, and the two relief lattices), and
// hilliness scales only the relief — multiplied by lerp(0.25, 1.0, h) so
// plains keep a quarter of the bumpiness and hills get all of it. Because
// relief goes both above and below the base, turning it down flattens the
// land without creating a step.
void ChunkGenerator::sample_land_raw(float x, float z, float& out_height,
                                     float& out_hilliness,
                                     float& out_mountain,
                                     float& out_desert, float& out_arid,
                                     float& out_temperature,
                                     float& out_humidity) const {
    // Node memo: every caller samples on world-aligned 4-block nodes, and
    // adjacent chunks re-ask for most of the same ones. The key is the two
    // coordinates' float bits, so any input — node or not — caches exactly.
    uint32_t bx = 0, bz = 0;
    std::memcpy(&bx, &x, sizeof(bx));
    std::memcpy(&bz, &z, sizeof(bz));
    const uint64_t key = (static_cast<uint64_t>(bx) << 32) | bz;
    if (const LandNodeSample* hit = land_node_cache_.find(key)) {
        out_height = hit->height;       out_hilliness = hit->hilliness;
        out_mountain = hit->mountain;   out_desert = hit->desert;
        out_arid = hit->arid;           out_temperature = hit->temperature;
        out_humidity = hit->humidity;
        return;
    }
    LandNodeSample v;
    sample_land_raw_compute(x, z, v.height, v.hilliness, v.mountain, v.desert,
                            v.arid, v.temperature, v.humidity);
    land_node_cache_.emplace(key, v);
    out_height = v.height;       out_hilliness = v.hilliness;
    out_mountain = v.mountain;   out_desert = v.desert;
    out_arid = v.arid;           out_temperature = v.temperature;
    out_humidity = v.humidity;
}

void ChunkGenerator::sample_land_raw_compute(float x, float z, float& out_height,
                                     float& out_hilliness,
                                     float& out_mountain,
                                     float& out_desert, float& out_arid,
                                     float& out_temperature,
                                     float& out_humidity) const {
    float sx = 0.0f, sz = 0.0f;
    warp_land_point(x, z, sx, sz);
    out_hilliness = hilliness_at(sx, sz);

    // Base: 12000-block elevation around height_base_y, damped to 70%
    // around sea level, then softened so the rise levels off around 150
    // blocks up (this stands in for the old per-biome height multipliers,
    // which hilliness now drives directly).
    float rise = (params.height_base_y +
        terrain_noise.noise_2d(sx * 0.0000833f, sz * 0.0000833f) * 500.0f -
        params.sea_level) * 0.7f;
    if (rise > 90.0f) rise = 90.0f + 60.0f * std::tanh((rise - 90.0f) / 60.0f);
    const float base = params.sea_level + rise;

    // Relief: ~1000-block detail plus ridged flow, both warped, plus the
    // mid (~500-block) and small (~150-block) relief lattices. The two
    // lattice terms are kept apart from detail/flow because the desert calm
    // below rescales only them.
    const float detail = terrain_noise.noise_2d(sx * 0.001f, sz * 0.001f) * 100.0f;
    const float flow = terrain_noise.fbm(sx * 0.0032f, sz * 0.0032f, 3, 0.5f, 1.0f) * 16.0f;
    const float mid_relief = sample_mid_relief(x, z);
    const float small_relief = sample_small_relief(x, z);
    const float relief = detail + flow + mid_relief + small_relief;
    const float hill_factor = lerp(0.25f, 1.0f, out_hilliness);
    out_height = base + relief * hill_factor;

    // Mountain regions: 0 = normal land, 1 = mountain core. A few broad
    // regions that rise gradually into landmarks on the horizon; the fade
    // near sea level leaves the sea floor alone.
    float m = smoothstep(0.15f, 0.55f,
        terrain_noise.noise_2d((sx + 31000.0f) * 0.0003f,
                               (sz - 27000.0f) * 0.0003f));
    m *= smoothstep(0.0f, 40.0f, out_height - params.sea_level);
    out_mountain = m;
    out_height += 160.0f * m;
    // Roughen: the same relief term again, scaled by the mountain mask, so
    // the core's bumps roughly double instead of rising as a smooth dome.
    out_height += relief * hill_factor * m;

    // Dry valleys: lower the land along the lines where this noise crosses
    // zero. The dip is deepest in the hills (hilliness-scaled) and fades to
    // half strength in the plains. Kept as a named dip: the desert calm
    // below adds the desert share back.
    const float n = terrain_noise.noise_2d((sx - 7000.0f) * 0.0025f,
                                           (sz + 3000.0f) * 0.0025f);
    const float valley = 1.0f - smoothstep(0.0f, 0.12f, std::abs(n));
    const float valley_dip = 20.0f * valley * lerp(0.5f, 1.0f, out_hilliness);
    out_height -= valley_dip;

    // Desert mask: hot climate at a warped point near this column,
    // per the climate plan — the latitude temperature field alone (humidity
    // no longer gates it). Both biome-facing fields stay lapse-free: a biome is a
    // region, so hills and dunes inside it must not locally cool below a
    // threshold and punch exclaves out of it (the lapse-adjusted pair
    // remains available through sample_climate_raw for height-aware
    // callers). The raw mask is kept as `arid` for the biome pick; the
    // faded copy below — forced to zero toward mountain regions and near
    // sea level — is what shapes the terrain, so neither dunes nor sand
    // ever run into a coast or a range while desert climate still reaches
    // the peaks. Carried out like the mountain mask: the biome pick
    // thresholds arid at 0.5 and the material pass reads the continuous
    // desert value for its edge.
    const float field_temperature = sample_temperature_raw(x, z);
    const float humidity = sample_humidity_raw(x, z);
    out_temperature = field_temperature;
    out_humidity = humidity;
    // Cold-country texture: extra small-scale jaggedness and trough lines
    // carved along a noise zero-crossing, both scaled by how far below the
    // snow threshold this column's temperature sits.
    const float cold = 1.0f - smoothstep(0.17f, 0.22f, field_temperature);
    // cold saturates to exactly 0.0f above the band, and both terms below
    // are then exact +/-0.0 adds — skipping them (and the tn read) is
    // bit-identical while saving a noise eval on every warm node.
    if (cold != 0.0f) {
        out_height += 0.5f * small_relief * hill_factor * cold;
        const float tn = terrain_noise.noise_2d((sx + 17000.0f) * 0.0009f,
                                                (sz - 13000.0f) * 0.0009f);
        const float trough = 1.0f - smoothstep(0.05f, 0.16f, std::abs(tn));
        out_height -= 35.0f * trough * cold;
    }
    // The mask's climate reads are warped (kDesertWarp*): two noise octaves
    // displace the sample point ~150 blocks at 400-block scale plus ~25 at
    // 60, so the desert border meanders instead of tracing the raw climate
    // contour. x and z get independent noise reads (offset phases) so the
    // displacement is a 2D meander, not a 1D slide.
    const float jx =
        climate_warp_noise.noise_2d(x * kDesertWarpFreq1, z * kDesertWarpFreq1) * kDesertWarpAmp1
        + climate_warp_noise.noise_2d((x + 5000.0f) * kDesertWarpFreq2,
                                      (z + 5000.0f) * kDesertWarpFreq2) * kDesertWarpAmp2;
    const float jz =
        climate_warp_noise.noise_2d((x - 5000.0f) * kDesertWarpFreq1,
                                    (z - 5000.0f) * kDesertWarpFreq1) * kDesertWarpAmp1
        + climate_warp_noise.noise_2d((x - 3000.0f) * kDesertWarpFreq2,
                                      (z - 3000.0f) * kDesertWarpFreq2) * kDesertWarpAmp2;
    const float wx = x + jx, wz = z + jz;
    const float hot = smoothstep(kDesertTempLow, kDesertTempHigh,
                                 sample_temperature_raw(wx, wz));
    const float arid = hot;
    out_arid = arid;
    float desert = arid;
    desert *= 1.0f - smoothstep(0.0f, kDesertMountainFadeMin, m);
    desert *= smoothstep(0.0f, 40.0f, out_height - params.sea_level);
    out_desert = desert;

    // Desert calm, applied as corrections now that the mask is final (every
    // height term above is additive, so this is exact): the mid/small relief
    // lattices calm toward kDesertReliefCalm and the valley dip fades out
    // halfway inside the mask.
    // The 3D-shaping share of the calm lives in shape_envelope, which reads
    // this same out_desert per column.
    const float relief_calm = lerp(1.0f, kDesertReliefCalm, out_desert);
    out_height += (relief_calm - 1.0f) * (mid_relief + small_relief) * hill_factor;
    out_height += valley_dip * out_desert * 0.5f;

    // Dunes: the wind-aligned wave train added back on top of the calmed
    // relief, scaled by the mask so crests die out before the sand does.
    if (out_desert > 0.0f) {
        out_height += dune_height(sx, sz) * out_desert;
    }
}

// All four land channels on the 4-block lattice (same idiom as the climate
// fields), so the chunk-cached lattice path and the per-call path are
// bit-identical.
void ChunkGenerator::sample_land_shape(float x, float z, float& out_height,
                                       float& out_hilliness,
                                       float& out_mountain,
                                       float& out_desert, float& out_arid,
                                       float& out_temperature,
                                       float& out_humidity) const {
    constexpr int32_t SPACING = 4;
    const int32_t cix = lattice_base(static_cast<int32_t>(std::floor(x)), SPACING);
    const int32_t ciz = lattice_base(static_cast<int32_t>(std::floor(z)), SPACING);
    const float fx = (x - static_cast<float>(cix)) / static_cast<float>(SPACING);
    const float fz = (z - static_cast<float>(ciz)) / static_cast<float>(SPACING);
    const float x0 = static_cast<float>(cix),        x1 = static_cast<float>(cix + SPACING);
    const float z0 = static_cast<float>(ciz),        z1 = static_cast<float>(ciz + SPACING);
    float h00 = 0.0f, h10 = 0.0f, h01 = 0.0f, h11 = 0.0f;
    float i00 = 0.0f, i10 = 0.0f, i01 = 0.0f, i11 = 0.0f;
    float m00 = 0.0f, m10 = 0.0f, m01 = 0.0f, m11 = 0.0f;
    float d00 = 0.0f, d10 = 0.0f, d01 = 0.0f, d11 = 0.0f;
    float a00 = 0.0f, a10 = 0.0f, a01 = 0.0f, a11 = 0.0f;
    float t00 = 0.0f, t10 = 0.0f, t01 = 0.0f, t11 = 0.0f;
    float u00 = 0.0f, u10 = 0.0f, u01 = 0.0f, u11 = 0.0f;
    sample_land_raw(x0, z0, h00, i00, m00, d00, a00, t00, u00);
    sample_land_raw(x1, z0, h10, i10, m10, d10, a10, t10, u10);
    sample_land_raw(x0, z1, h01, i01, m01, d01, a01, t01, u01);
    sample_land_raw(x1, z1, h11, i11, m11, d11, a11, t11, u11);
    out_height = lerp(lerp(h00, h10, fx), lerp(h01, h11, fx), fz);
    out_hilliness = lerp(lerp(i00, i10, fx), lerp(i01, i11, fx), fz);
    out_mountain = lerp(lerp(m00, m10, fx), lerp(m01, m11, fx), fz);
    out_desert = lerp(lerp(d00, d10, fx), lerp(d01, d11, fx), fz);
    out_arid = lerp(lerp(a00, a10, fx), lerp(a01, a11, fx), fz);
    out_temperature = lerp(lerp(t00, t10, fx), lerp(t01, t11, fx), fz);
    out_humidity = lerp(lerp(u00, u10, fx), lerp(u01, u11, fx), fz);
}

// 150-block-scale relief: coarse lattice + bilinear lerp, world-anchored
// (lattice_base) so every chunk reads the same global nodes — no seams.
float ChunkGenerator::sample_small_relief(float x, float z) const {
    const int32_t SP = static_cast<int32_t>(params.small_lattice_spacing);
    const int32_t nx0 = lattice_base(static_cast<int32_t>(std::floor(x)), SP);
    const int32_t nz0 = lattice_base(static_cast<int32_t>(std::floor(z)), SP);
    const float fx = (x - static_cast<float>(nx0)) / static_cast<float>(SP);
    const float fz = (z - static_cast<float>(nz0)) / static_cast<float>(SP);
    const auto n_at = [&](int32_t px, int32_t pz) {
        return terrain_noise.noise_2d(static_cast<float>(px) * params.small_frequency,
                                      static_cast<float>(pz) * params.small_frequency);
    };
    // Every caller samples on the 4-block land lattice, so with SP=2 the
    // fractional part is always 0 and three of the four reads would carry
    // zero weight. The early-out is exact for any input, on-node or not.
    if (fx == 0.0f && fz == 0.0f) {
        return params.small_amplitude * n_at(nx0, nz0);
    }
    const float v00 = n_at(nx0, nz0), v10 = n_at(nx0 + SP, nz0);
    const float v01 = n_at(nx0, nz0 + SP), v11 = n_at(nx0 + SP, nz0 + SP);
    return params.small_amplitude * lerp(lerp(v00, v10, fx), lerp(v01, v11, fx), fz);
}

// 500-block-scale relief (64x64 lattice samples per ~500-block area,
// bilinearly lerped between nodes). The lattice is world-anchored
// (lattice_base) so every chunk reads the same global nodes — no seams.
float ChunkGenerator::sample_mid_relief(float x, float z) const {
    const int32_t SP = static_cast<int32_t>(params.mid_lattice_spacing);
    const int32_t nx0 = lattice_base(static_cast<int32_t>(std::floor(x)), SP);
    const int32_t nz0 = lattice_base(static_cast<int32_t>(std::floor(z)), SP);
    const float fx = (x - static_cast<float>(nx0)) / static_cast<float>(SP);
    const float fz = (z - static_cast<float>(nz0)) / static_cast<float>(SP);
    const auto n_at = [&](int32_t px, int32_t pz) {
        return terrain_noise.noise_2d(static_cast<float>(px) * params.mid_frequency,
                                      static_cast<float>(pz) * params.mid_frequency);
    };
    // Same on-node degeneracy as sample_small_relief: callers land on the
    // 4-block lattice, so half the nodes sit exactly on an 8-block node.
    if (fx == 0.0f && fz == 0.0f) {
        return params.mid_amplitude * n_at(nx0, nz0);
    }
    const float v00 = n_at(nx0, nz0), v10 = n_at(nx0 + SP, nz0);
    const float v01 = n_at(nx0, nz0 + SP), v11 = n_at(nx0 + SP, nz0 + SP);
    return params.mid_amplitude * lerp(lerp(v00, v10, fx), lerp(v01, v11, fx), fz);
}

// Large-region mask deciding where terrain becomes volumetric/unusual.
// Changes over hundreds of blocks, so the transition feels geological.
// Ranges [0,1]: smoothstep over the raw fBm keeps most of the world at
// low weirdness (gentle shaping) with scattered strong zones. The pre-strip
// version multiplied by an elevation term that no longer exists here, so
// the mask is purely the smoothstep field now.
//
// Node value at a lattice node: one fBm read. The mask varies over
// hundreds of blocks, so the 4-block lattice read below loses nothing a
// viewer could see, and it takes the per-column cost from one fBm eval to
// a share of one node eval.
float ChunkGenerator::sample_weirdness_node(float x, float z) const {
    const float raw = weirdness_noise.fbm(
        x + 12000.0f, z - 12000.0f, 3, 0.5f, params.weirdness_scale);
    return smoothstep(params.weirdness_low, params.weirdness_high, raw);
}

// The mask at an arbitrary column: bilinear over the four surrounding
// world-anchored nodes (same idiom as sample_land_shape), which is exactly
// what the chunk lattice's cached weird_ grid reads back.
float ChunkGenerator::sample_weirdness(float x, float z) const {
    constexpr int32_t SPACING = ChunkGeneratorLattice::SPACING;
    const int32_t cix = lattice_base(static_cast<int32_t>(std::floor(x)), SPACING);
    const int32_t ciz = lattice_base(static_cast<int32_t>(std::floor(z)), SPACING);
    const float fx = (x - static_cast<float>(cix)) / static_cast<float>(SPACING);
    const float fz = (z - static_cast<float>(ciz)) / static_cast<float>(SPACING);
    const float x0 = static_cast<float>(cix),        x1 = static_cast<float>(cix + SPACING);
    const float z0 = static_cast<float>(ciz),        z1 = static_cast<float>(ciz + SPACING);
    const float v00 = sample_weirdness_node(x0, z0);
    const float v10 = sample_weirdness_node(x1, z0);
    const float v01 = sample_weirdness_node(x0, z1);
    const float v11 = sample_weirdness_node(x1, z1);
    return lerp(lerp(v00, v10, fx), lerp(v01, v11, fx), fz);
}

// Land biome at a 4-block lattice node (world coords, multiples of
// ChunkGeneratorLattice::SPACING): Mountains inside a mountain region,
// Hills where the land is hilly, Plains where it is not. This is the node
// value the chunk path caches, so both paths agree bit-for-bit. Ocean
// never appears here — it is the below-sea override applied after the
// height is built.
BiomeType ChunkGenerator::biome_at_node_raw(int32_t nx, int32_t nz) const {
    float height = 0.0f, hilliness = 0.0f, mountain = 0.0f, desert = 0.0f;
    float arid = 0.0f;
    float temperature = 0.0f, humidity = 0.0f;
    sample_land_raw(static_cast<float>(nx), static_cast<float>(nz),
                    height, hilliness, mountain, desert, arid,
                    temperature, humidity);
    return land_biome_at(hilliness, mountain, height, params.sea_level, arid,
                         temperature, humidity);
}

// Blended knobs at a single lattice node (single-point path).
BiomeAmplification ChunkGenerator::blend_amplification_node(int32_t nx, int32_t nz) const {
    return blend_amplitudes([&](int32_t di, int32_t dj) {
        return biome_at_node_raw(nx + di * ChunkGeneratorLattice::SPACING,
                                 nz + dj * ChunkGeneratorLattice::SPACING);
    });
}

// Blended knobs at an arbitrary column: the four surrounding lattice
// nodes are blended and bilinearly interpolated, mirroring the climate
// samplers' lattice structure.
BiomeAmplification ChunkGenerator::blend_amplification_at(int32_t world_x, int32_t world_z) const {
    constexpr int32_t SP = ChunkGeneratorLattice::SPACING;
    const int32_t x0 = lattice_base(world_x, SP);
    const int32_t z0 = lattice_base(world_z, SP);
    const float fx = static_cast<float>(world_x - x0) / static_cast<float>(SP);
    const float fz = static_cast<float>(world_z - z0) / static_cast<float>(SP);
    const BiomeAmplification v00 = blend_amplification_node(x0, z0);
    const BiomeAmplification v10 = blend_amplification_node(x0 + SP, z0);
    const BiomeAmplification v01 = blend_amplification_node(x0, z0 + SP);
    const BiomeAmplification v11 = blend_amplification_node(x0 + SP, z0 + SP);
    BiomeAmplification out;
    out.weirdness_size = lerp(lerp(v00.weirdness_size, v10.weirdness_size, fx),
                              lerp(v01.weirdness_size, v11.weirdness_size, fx), fz);
    return out;
}

// Per-column 3D-shaping envelope (declared in chunk_generator.hpp). The squish
// branch replaces the biome's envelope with one scaled to the kept region:
// strength and reach shrink by band_outer / SURFACE_BAND_OUTER, so a squished
// surface keeps the proportions of the real one (how far the displacement ramps
// in, how far it can reach) at the region's size. Both the envelope and the
// kept region grow with squish::span, so the shrink factor only reaches full
// scale at span 9-10; what matters for the scheduler is that the reach is the
// band_outer the height range was padded by, so no surface can leave the kept
// region and the band filter's window is exact rather than a guess.
ChunkGenerator::ShapeEnvelope ChunkGenerator::shape_envelope(float weirdness,
                                                            float weirdness_size,
                                                            float desert) const {
    const float size = std::max(weirdness_size, 0.0f);
    // Desert calm: the displacement drops to a tenth inside the mask. The
    // band reach is left alone — it is the envelope's extent, not an amount,
    // and density_margin is sized from the config maximum anyway.
    const float calm = lerp(1.0f, kDesertShapeCalm, desert);
    ShapeEnvelope e;
    e.strength = lerp(params.shape_strength_min, params.shape_strength_max,
                      clamp01(weirdness)) * size * calm;
    if (params.squish_enabled) {
        const float outer = squish::band_outer(params);
        e.strength *= outer / SURFACE_BAND_OUTER;
        e.band_inner = squish::band_inner(params);
        e.band_outer = outer;
        return e;
    }
    e.band_inner = SURFACE_BAND_INNER * size;
    e.band_outer = SURFACE_BAND_OUTER * size;
    return e;
}

// Effective knob for a column: with blending disabled (radius 0) every
// column uses its own biome's knob exactly — the interpolated blend field
// is ignored so a border is a clean step, not a 4-block lerp. With blending
// enabled, land biomes use the blended field (ramps across borders). Ocean
// columns still take the ocean biome's own knob for the 3D shaping (the
// blend field is biome-derived and never contains ocean).
//
// Returned by value: `blended` is a temporary at several call sites, so a
// reference to it would dangle as soon as the call expression ended.
BiomeAmplification ChunkGenerator::amplification_for(BiomeType biome,
                                            const BiomeAmplification& blended) const {
    const size_t ix = static_cast<size_t>(biome);
    if (params.climate_blend_radius_nodes <= 0) {
        return biome_config.amplification[ix];
    }
    return (biome == BiomeType::Ocean)
        ? biome_config.amplification[static_cast<size_t>(BiomeType::Ocean)]
        : blended;
}

// Weirdness mask for a column, driven by the same hilliness that scaled the
// terrain's relief: the gain lerps 0.6 -> 1.0 and the floor lerps 1.0 -> 1.1
// (i.e. a mask floor of 0 -> 0.1) across hilliness, then the result is
// clamped to [0, 1] so the shaping strength stays within
// [shape_strength_min, max].
float ChunkGenerator::amplified_weirdness(float raw_mask, float hilliness) const {
    const float gain = lerp(0.6f, 1.0f, hilliness);
    const float floor_mask = lerp(1.0f, 1.1f, hilliness) - 1.0f;
    return clamp01(std::max(raw_mask * gain, floor_mask));
}

// Cheaper than sample_column: only the land shape, no biome/lake evaluation.
// The scheduler's surface estimate tracks the generated surface exactly —
// the column height IS the (bedrock-floored, squish-mapped) land height now
// that no per-biome height amplification remains.
float ChunkGenerator::quick_height_estimate(int32_t world_x, int32_t world_z) const {
    float land_height = 0.0f, hilliness = 0.0f, mountain = 0.0f, desert = 0.0f;
    float arid = 0.0f;
    float temperature = 0.0f, humidity = 0.0f;
    sample_land_shape(static_cast<float>(world_x), static_cast<float>(world_z),
                      land_height, hilliness, mountain, desert, arid,
                      temperature, humidity);
    const float height = std::max(static_cast<float>(params.bedrock_height) + 1.0f,
                                  land_height);
    // Routed through the squish map so this estimate keeps tracking the
    // generated surface when the toggle is on (identity when it is off).
    return squish::height(params, height);
}

} // namespace VoxelEngine
