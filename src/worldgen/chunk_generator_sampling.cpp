// The generator's sampling layer: the noise fields' per-chunk and per-point
// queries — the climate fields and their domain warp, the macro land shape with
// its two relief lattices, the weirdness mask, the amplification blend that
// carries a column between two biomes' knobs, and the quick height estimate the
// scheduler cross-checks against. The per-cell density read that runs inside
// the generation loop stays inline in worldgen/chunk_generator.hpp so that
// loop can still inline it. Construction, the parameter accessors and the
// debug forwarders live in chunk_generator_sampling_setup.cpp.

#include "worldgen/chunk_generator.hpp"
#include "worldgen/eroded_field.hpp"
#include "worldgen/eroded_field_cache.hpp"

namespace VoxelEngine {

namespace {

// Field height units -> blocks around sea level. The field's land range is
// roughly kErodedSeaLevel to ~0.9; this scale puts that at ~200..600 blocks,
// and the ocean amplification then pulls seabeds toward (but not into)
// bedrock. Tunable constant until the macro field earns a TerrainParams knob.
constexpr float kErodedHeightScale = 800.0f;
// Discharge (field flow units) at which a cell carries a visible stream —
// the same threshold the terrain preview uses to draw rivers.
constexpr float kErodedRiverFlow = 90.0f;

// Fractional grid coordinate of world block wx inside field f, for
// sample_channel's bilinear read. origin_* are world CELL coordinates.
float field_gx(const ErodedField& f, int32_t wx) {
    return static_cast<float>(static_cast<double>(wx) / kErodedCellBlocks -
                              static_cast<double>(f.origin_x));
}
float field_gz(const ErodedField& f, int32_t wz) {
    return static_cast<float>(static_cast<double>(wz) / kErodedCellBlocks -
                              static_cast<double>(f.origin_z));
}

} // namespace

// The field covering world block (wx, wz), or nullptr when no cache is wired
// or the region is not baked yet (non-blocking callers only — see
// set_field_source).
std::shared_ptr<const ErodedField> ChunkGenerator::field_for(int32_t wx, int32_t wz) const {
    if (field_cache_ == nullptr) return nullptr;
    return field_blocking_ ? field_cache_->field_at(wx, wz)
                           : field_cache_->field_at_try(wx, wz);
}

// Lake/river surface for a column from the field's water and flow channels.
// Lakes carry their own surface height (mapped like terrain); rivers are
// thin water over the carved bed. -1 means dry land — the caller keeps
// whatever water_level the procedural column sample produced (ocean seas).
float ChunkGenerator::field_water_level(int32_t wx, int32_t wz,
                                        float terrain_height) const {
    const auto f = field_for(wx, wz);
    if (!f) return -1.0f;
    // Ocean columns keep the procedural sea level: a river's discharge can
    // reach the coast, and overriding water_level there would drain the sea
    // to the river's height. (Under the squish test toggle every height sits
    // below sea_level, so field water simply never applies — safe.)
    if (terrain_height < params.sea_level) return -1.0f;
    const float gx = field_gx(*f, wx);
    const float gz = field_gz(*f, wz);
    const float w = sample_channel(f->water, f->size, gx, gz);
    if (w > 0.0f) {
        const float level = params.sea_level + (w - kErodedSeaLevel) * kErodedHeightScale;
        // The column's biome amplification can sit the terrain above the raw
        // mapping; the surface must still be water, not buried ground.
        return std::max(level, terrain_height + 1.0f);
    }
    if (sample_channel(f->flow, f->size, gx, gz) >= kErodedRiverFlow) {
        return terrain_height + 2.0f;
    }
    return -1.0f;
}

// -------------------------------------------------------------------------
// Noise sampling
// -------------------------------------------------------------------------
// Continentalness: how "inland vs basin" a column is, [0,1]. This is the
// 12000-block base layer of the macro height stack — the layer that sets
// the broad elevation, so continents sit high and ocean basins low. The
// raw base noise is read directly (no domain warp: displacement is <1% of
// a 12000-block feature) and normalized around 0.5; the current sea-level
// margin puts the coast near cont ~0.39. Generation does not gate on it
// (land biomes come from the climate grid and oceans are the final
// below-sea stage) — it is carried in ColumnSample so biome selection can
// compare a column against each biome's preferred_continentalness.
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
    // Baked macro field wins when its region is available: the climate the
    // world was actually eroded under, not a lookalike noise field.
    if (const auto f = field_for(static_cast<int32_t>(x), static_cast<int32_t>(z))) {
        return clamp01(sample_channel(f->temperature, f->size,
                                      field_gx(*f, static_cast<int32_t>(x)),
                                      field_gz(*f, static_cast<int32_t>(z))));
    }
    // One coarse feature spans ~1/scale blocks (0.000125 -> ~8000).
    float wx, wz;
    warp_climate_point(x, z, wx, wz);
    return clamp01((temp_noise.noise_2d(wx * params.climate_temp_scale,
                                        wz * params.climate_temp_scale) + 1.0f) * 0.5f);
}

float ChunkGenerator::sample_humidity_raw(float x, float z) const {
    if (const auto f = field_for(static_cast<int32_t>(x), static_cast<int32_t>(z))) {
        return clamp01(sample_channel(f->wetness, f->size,
                                      field_gx(*f, static_cast<int32_t>(x)),
                                      field_gz(*f, static_cast<int32_t>(z))));
    }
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
    // The chunk-cached climate lattice calls this directly (not the two
    // single-field samplers), so the field branch has to live here too.
    if (const auto f = field_for(static_cast<int32_t>(x), static_cast<int32_t>(z))) {
        const int32_t wx = static_cast<int32_t>(x);
        const int32_t wz = static_cast<int32_t>(z);
        out_temperature = clamp01(sample_channel(f->temperature, f->size,
                                                  field_gx(*f, wx), field_gz(*f, wz)));
        out_humidity = clamp01(sample_channel(f->wetness, f->size,
                                              field_gx(*f, wx), field_gz(*f, wz)));
        return;
    }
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
    // sample_column_with_climate, after this land biome has shaped the
    // terrain. cont is sampled and carried (real value, from the 12000-
    // block base layer) so selection can later compare against each
    // biome's preferred_continentalness.
    return land_biome_from_grid(temperature, humidity);
}

// Raw macro surface height at a world point: the full noise stack
// (12000-block base + ~1000-block detail + ridged flow + the two relief
// fields), read through the recursive anisotropic domain warp. This is
// the per-lattice-node evaluation; sample_land_shape interpolates it on
// the 4-block lattice, and the chunk generator caches it on a per-chunk
// lattice (81 evaluations instead of 4 per column).
float ChunkGenerator::sample_land_shape_raw(float x, float z) const {
    // Baked macro field: the eroded height channel IS the macro surface, in
    // field units mapped to blocks around sea level. The procedural relief
    // fields stay out — they are not erosion-aware and would fill the carved
    // channels and lake beds the field just cut; sub-cell detail comes from
    // the 3D density shaping instead.
    if (const auto f = field_for(static_cast<int32_t>(x), static_cast<int32_t>(z))) {
        const int32_t wx = static_cast<int32_t>(x);
        const int32_t wz = static_cast<int32_t>(z);
        const float h = sample_channel(f->height, f->size,
                                       field_gx(*f, wx), field_gz(*f, wz));
        return params.sea_level + (h - kErodedSeaLevel) * kErodedHeightScale;
    }
    // Domain warp: displace the sample point with a low-frequency noise
    // field before reading the terrain, so contour lines and ridges flow
    // instead of reading as isotropic noise blobs. Two warp octaves, the
    // second offset by the first (recursive warping); x/z warped by
    // different amplitudes (anisotropic) so landforms get a directional
    // grain. Amplitudes are in blocks (~500-block warp field wavelength).
    float wx1 = terrain_noise.noise_2d(x * 0.002f, z * 0.002f) * params.macro_warp_amp_x1;
    float wz1 = terrain_noise.noise_2d((x + 5000.0f) * 0.002f, (z + 5000.0f) * 0.002f) * params.macro_warp_amp_z1;
    float wx2 = terrain_noise.noise_2d((x + wx1) * 0.0018f, (z + wz1) * 0.0018f) * params.macro_warp_amp_x2;
    float wz2 = terrain_noise.noise_2d((x + wx1 + 5000.0f) * 0.0018f, (z + wz1 + 5000.0f) * 0.0018f) * params.macro_warp_amp_z2;
    const float sx = x + wx1 + wx2;
    const float sz = z + wz1 + wz2;

    // Single noise layer (terrain_noise): 12000-block base plus
    // ~1000-block detail, both sampled through the warped domain.
    float base_height = params.height_base_y + terrain_noise.noise_2d(sx * 0.0000833f, sz * 0.0000833f) * 500.0f;
    float detail = terrain_noise.noise_2d(sx * 0.001f, sz * 0.001f) * 100.0f;

    // Light mid-frequency ridged detail, also warped. This is the
    // wavelength band (~300-block, down to ~80) where the +/-50-block
    // warp actually bends contours into flowing ridges instead of
    // smearing features 10x larger than the displacement.
    float flow = terrain_noise.fbm(sx * 0.0032f, sz * 0.0032f, 3, 0.5f, 1.0f) * 16.0f;
    return base_height + detail + flow
         + sample_mid_relief(x, z) + sample_small_relief(x, z);
}

// Single noise layer controlling height - minimal terrain. Sampled on
// the 4-block lattice (temperature/humidity are unused inputs), the same
// lattice idiom as the climate fields, so the chunk-cached lattice path
// and the per-call path are bit-identical.
float ChunkGenerator::sample_land_shape(float x, float z, float /*temperature*/, float /*humidity*/) const {
    constexpr int32_t SPACING = 4;
    const int32_t cix = lattice_base(static_cast<int32_t>(std::floor(x)), SPACING);
    const int32_t ciz = lattice_base(static_cast<int32_t>(std::floor(z)), SPACING);
    const float fx = (x - static_cast<float>(cix)) / static_cast<float>(SPACING);
    const float fz = (z - static_cast<float>(ciz)) / static_cast<float>(SPACING);
    const float x0 = static_cast<float>(cix),        x1 = static_cast<float>(cix + SPACING);
    const float z0 = static_cast<float>(ciz),        z1 = static_cast<float>(ciz + SPACING);
    const float h00 = sample_land_shape_raw(x0, z0), h10 = sample_land_shape_raw(x1, z0);
    const float h01 = sample_land_shape_raw(x0, z1), h11 = sample_land_shape_raw(x1, z1);
    return lerp(lerp(h00, h10, fx), lerp(h01, h11, fx), fz);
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
float ChunkGenerator::sample_weirdness(float x, float z) const {
    float raw = weirdness_noise.fbm(
        x + 12000.0f, z - 12000.0f, 3, 0.5f, params.weirdness_scale);
    return smoothstep(params.weirdness_low, params.weirdness_high, raw);
}

// Climate biome at a 4-block lattice node (world coords, multiples of
// ChunkGeneratorLattice::SPACING), evaluated from the raw samplers. This is the
// node value the chunk path caches, so both paths agree bit-for-bit.
BiomeType ChunkGenerator::biome_at_node_raw(int32_t nx, int32_t nz) const {
    float temperature = 0.0f, humidity = 0.0f;
    sample_climate_raw(static_cast<float>(nx), static_cast<float>(nz), temperature, humidity);
    // The grid ignores continentalness, so it is no longer sampled here.
    return biome_from_climate(temperature, humidity, 0.0f);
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
    out.height = lerp(lerp(v00.height, v10.height, fx), lerp(v01.height, v11.height, fx), fz);
    out.weirdness = lerp(lerp(v00.weirdness, v10.weirdness, fx),
                         lerp(v01.weirdness, v11.weirdness, fx), fz);
    out.min_weirdness = lerp(lerp(v00.min_weirdness, v10.min_weirdness, fx),
                             lerp(v01.min_weirdness, v11.min_weirdness, fx), fz);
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
                                                            float weirdness_size) const {
    const float size = std::max(weirdness_size, 0.0f);
    ShapeEnvelope e;
    e.strength = lerp(params.shape_strength_min, params.shape_strength_max,
                      clamp01(weirdness)) * size;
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

// Effective knobs for a column: with blending disabled (radius 0) every
// column uses its own biome's knobs exactly — the interpolated blend
// field is ignored so a border is a clean step, not a 4-block lerp. With
// blending enabled, land biomes use the blended field (ramps across
// borders). Ocean columns still take the ocean biome's own knobs for the
// 3D shaping (the blend field is climate-derived and never contains
// ocean); the ocean's macro seabed height is no longer set here — it
// keeps the height the land biome gave it before the ocean override.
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

// Weirdness mask for a column: the raw 2D mask scaled by the column's
// amplification knobs (own biome at radius 0, blended field on land
// otherwise), never allowed
// below the minimum mask floor, then clamped to [0, 1] so the shaping
// strength stays within [shape_strength_min, max]. The floor is
// expressed as an offset above neutral: 1.0 = no floor, 1.1 floors the
// mask at 0.1.
float ChunkGenerator::amplified_weirdness(float raw_mask, const BiomeAmplification& a) const {
    const float floor_mask = std::max(0.0f, a.min_weirdness - 1.0f);
    return clamp01(std::max(raw_mask * a.weirdness, floor_mask));
}

// Cheaper than sample_column: only land shape, no biome/lake evaluation.
// Mirrors sample_column's effective height amplification (own biome at
// radius 0, the blended field on land otherwise) so the scheduler's
// surface estimate tracks the generated surface when it is tuned.
float ChunkGenerator::quick_height_estimate(int32_t world_x, int32_t world_z) const {
    float x = static_cast<float>(world_x);
    float z = static_cast<float>(world_z);
    float t = sample_temperature(x, z);
    float h = sample_humidity(x, z);
    const float cont = sample_continentalness(x, z);
    const float raw = sample_land_shape(x, z, t, h);
    const BiomeType biome = (raw >= params.sea_level)
        ? biome_from_climate(t, h, cont)
        : BiomeType::Ocean;
    const BiomeAmplification amp = amplification_for(
        biome, params.climate_blend_radius_nodes > 0
                   ? blend_amplification_at(world_x, world_z)
                   : BiomeAmplification{});
    // Routed through the squish map so this estimate keeps tracking the
    // generated surface when the toggle is on (identity when it is off).
    return squish::height(params,
                          params.sea_level + (raw - params.sea_level) * amp.height);
}

} // namespace VoxelEngine
