// The generator's sampling layer: the noise fields' per-chunk and per-point
// queries — the climate fields and their domain warp, the macro land shape with
// its two relief lattices, the weirdness mask, the amplification blend that
// carries a column between two biomes' knobs, and the quick height estimate the
// scheduler cross-checks against. The per-cell density read that runs inside
// the generation loop stays inline in worldgen/chunk_generator.hpp so that
// loop can still inline it. Construction, the parameter accessors and the
// debug forwarders live in chunk_generator_sampling_setup.cpp.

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

// Raw climate value at a world point; used as the lattice corner samples
// below. The coarse field is read at a domain-warped position so its
// contours flow and meander instead of drawing smooth lines.
float ChunkGenerator::sample_temperature_raw(float x, float z) const {
    // One coarse feature spans ~1/scale blocks (0.000125 -> ~8000).
    float wx, wz;
    warp_climate_point(x, z, wx, wz);
    return clamp01((temp_noise.noise_2d(wx * params.climate_temp_scale,
                                        wz * params.climate_temp_scale) + 1.0f) * 0.5f);
}

float ChunkGenerator::sample_humidity_raw(float x, float z) const {
    float wx, wz;
    warp_climate_point(x, z, wx, wz);
    return clamp01((humidity_noise.noise_2d(wx * params.climate_humidity_scale,
                                            wz * params.climate_humidity_scale) + 1.0f) * 0.5f);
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

void ChunkGenerator::sample_climate_raw(float x, float z, float& out_temperature,
                                        float& out_humidity) const {
    // One warp for both fields: the two per-field samplers below warp the same
    // point with the same amplitudes, so sharing it halves the warp's noise
    // reads wherever both are needed (the climate lattice does so at every node).
    float wx = 0.0f, wz = 0.0f;
    warp_climate_point(x, z, wx, wz);
    out_temperature = clamp01((temp_noise.noise_2d(wx * params.climate_temp_scale,
                                                   wz * params.climate_temp_scale) + 1.0f) * 0.5f);
    out_humidity = clamp01((humidity_noise.noise_2d(wx * params.climate_humidity_scale,
                                                    wz * params.climate_humidity_scale) + 1.0f) * 0.5f);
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

BiomeType ChunkGenerator::land_biome_for_hilliness(float hilliness) {
    return hilliness > 0.5f ? BiomeType::Hills : BiomeType::Plains;
}

// Mountains needs the mask AND the elevation: mask > kMountainBiomeMinMask
// keeps tall regular hills out (they sit outside every mountain region),
// height > sea_level + kMountainBiomeMinHeight drops the valleys and low
// pockets inside a region that would otherwise read as plains. Desert sits
// between: the climate mask already fades to zero inside mountain regions
// and near sea level, so a bare > 0.5 read is enough here.
BiomeType ChunkGenerator::land_biome_at(float hilliness, float mountain,
                                        float height, float sea_level,
                                        float desert) {
    if (mountain > kMountainBiomeMinMask &&
        height > sea_level + kMountainBiomeMinHeight) {
        return BiomeType::Mountains;
    }
    if (desert > kDesertBiomeMin) {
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
                                     float& out_desert) const {
    float sx = 0.0f, sz = 0.0f;
    warp_land_point(x, z, sx, sz);
    out_hilliness = hilliness_at(sx, sz);

    // Base: 12000-block elevation around height_base_y, damped to 70%
    // around sea level (this stands in for the old per-biome height
    // multipliers, which hilliness now drives directly).
    const float base = params.sea_level +
        (params.height_base_y +
         terrain_noise.noise_2d(sx * 0.0000833f, sz * 0.0000833f) * 500.0f -
         params.sea_level) * 0.7f;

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
    out_height += 100.0f * m;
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

    // Desert mask: hot AND dry climate at this world point (the climate
    // fields carry their own domain warp, so the mask meanders with them).
    // It is forced to zero toward mountain regions and near sea level, so
    // neither dunes nor sand ever run into a coast or a range. Carried out
    // like the mountain mask: the biome pick thresholds it at 0.5 and the
    // material pass reads the continuous value for its patchy edge.
    float temperature = 0.0f, humidity = 0.0f;
    sample_climate_raw(x, z, temperature, humidity);
    const float hot = smoothstep(kDesertTempLow, kDesertTempHigh, temperature);
    const float dry = 1.0f - smoothstep(kDesertHumLow, kDesertHumHigh, humidity);
    float desert = hot * dry;
    desert *= 1.0f - smoothstep(0.0f, kMountainBiomeMinMask, m);
    desert *= smoothstep(0.0f, 40.0f, out_height - params.sea_level);
    desert = 0.0f;  // shelved until climate is reworked
    out_desert = desert;

    // Desert calm, applied as corrections now that the mask is final (every
    // height term above is additive, so this is exact): the mid/small relief
    // lattices drop to a third and the valley dip fades out inside the mask.
    // The 3D-shaping share of the calm lives in shape_envelope, which reads
    // this same out_desert per column.
    const float relief_calm = lerp(1.0f, kDesertReliefCalm, out_desert);
    out_height += (relief_calm - 1.0f) * (mid_relief + small_relief) * hill_factor;
    out_height += valley_dip * out_desert;

    // Dunes: the wind-aligned wave train added back on top of the calmed
    // relief, scaled by the mask so crests die out before the sand does.
    // The mask is shelved at 0 today, so skip the two noise reads entirely.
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
                                       float& out_desert) const {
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
    sample_land_raw(x0, z0, h00, i00, m00, d00);
    sample_land_raw(x1, z0, h10, i10, m10, d10);
    sample_land_raw(x0, z1, h01, i01, m01, d01);
    sample_land_raw(x1, z1, h11, i11, m11, d11);
    out_height = lerp(lerp(h00, h10, fx), lerp(h01, h11, fx), fz);
    out_hilliness = lerp(lerp(i00, i10, fx), lerp(i01, i11, fx), fz);
    out_mountain = lerp(lerp(m00, m10, fx), lerp(m01, m11, fx), fz);
    out_desert = lerp(lerp(d00, d10, fx), lerp(d01, d11, fx), fz);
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
    sample_land_raw(static_cast<float>(nx), static_cast<float>(nz),
                    height, hilliness, mountain, desert);
    return land_biome_at(hilliness, mountain, height, params.sea_level, desert);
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
    sample_land_shape(static_cast<float>(world_x), static_cast<float>(world_z),
                      land_height, hilliness, mountain, desert);
    const float height = std::max(static_cast<float>(params.bedrock_height) + 1.0f,
                                  land_height);
    // Routed through the squish map so this estimate keeps tracking the
    // generated surface when the toggle is on (identity when it is off).
    return squish::height(params, height);
}

} // namespace VoxelEngine
