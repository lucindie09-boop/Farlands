#ifndef FARLANDS_CHUNK_GENERATOR_SAMPLING_HPP
#define FARLANDS_CHUNK_GENERATOR_SAMPLING_HPP

// ChunkGenerator's private sampling declarations: the climate samplers and
// their domain warp, the land-shape and relief fields, the biome-selection
// rule, and the amplification-blend window machinery. Included INSIDE the
// class body by chunk_generator.hpp so the header keeps its headroom under
// the file-size gate; everything here is a member declaration whose
// definition lives in chunk_generator_sampling.cpp (the debug forwarders in
// chunk_generator_sampling_setup.cpp). The types referenced are already
// declared earlier in the class or by the headers chunk_generator.hpp
// includes, so this file is not meant to be included anywhere else.

    // Included inside the class body, so these members sit in the private
    // section between the math helpers and the public sampling API.

    // Coast-humidity cell memo (climate plan): coast_at_cell costs eight
    // rough-height probes and every climate node on the 64-block cell
    // shares the value, so it is computed once per cell per generator.
    // Generators are thread-confined (thread_local per worker), so the
    // mutable cache needs no lock; set_params clears it, but only when one
    // of the inputs coast_at_cell actually reads changes (seed, sea level,
    // base height, land-warp amplitudes) — set_params runs per chunk job,
    // so an unconditional clear would never let the memo survive.
    mutable std::unordered_map<uint64_t, float> coast_cells_;
    // The inputs the memo was filled under; compared in set_params.
    struct CoastMemoKey {
        int32_t seed;
        float sea_level;
        float height_base_y;
        float warp_x1, warp_z1, warp_x2, warp_z2;
    } coast_memo_key_{};

    // Blurred-coast memo: coast_cell_blurred averages nine coast_cells_
    // entries, and every climate node asks for the same handful of cells —
    // caching the mean turns ~36 map finds per node into ~4. Same inputs
    // and invalidation as coast_cells_, so it clears with it.
    mutable std::unordered_map<uint64_t, float> coast_blur_cells_;

    // Land-shape node memo: every sample_land_raw call lands on a
    // world-aligned 4-block node, and neighbouring chunks re-ask for most
    // of the same nodes (the amplification bio-grid ring overlaps ~2/3
    // between adjacent chunks at the shipped blend radius). Keyed on the
    // two coordinates' float bits — exact for any input, node or not.
    // Generators are thread-confined, so the mutable cache needs no lock;
    // set_params clears it when TerrainParams::fingerprint moves, which
    // covers every field the sampler can read.
    struct LandNodeSample {
        float height;
        float hilliness;
        float mountain;
        float desert;
        float arid;
        float temperature;
        float humidity;
    };
    static constexpr size_t kLandNodeCacheCap = 16384;
    mutable NodeCacheT<LandNodeSample> land_node_cache_{kLandNodeCacheCap};
    uint64_t land_memo_fingerprint_ = 0;

    float sample_continentalness(float x, float z) const;
    // The per-node climate pair: temperature is the latitude field minus the
    // height lapse (no warp — the bands run east to west); humidity is still
    // the warped noise field pending coast humidity. `height` is the
    // column's land height: temperature drops with it
    // (kTempLapseRate per block above sea_level + kTempLapseStart).
    void sample_climate_raw(float x, float z, float height,
                            float& out_temperature, float& out_humidity) const;
    void warp_climate_point(float x, float z, float& out_x, float& out_z) const;
    // The (x,z) temperature field: latitude bands plus wobble, before the
    // height lapse. sample_temperature_raw clamps it; sample_climate_raw
    // subtracts the lapse first.
    float temperature_field(float x, float z) const;
    // temperature_field minus the height lapse, clamped to [0,1].
    float temperature_at(float x, float z, float height) const;
    float sample_temperature_raw(float x, float z) const;
    float sample_humidity_raw(float x, float z) const;
    float sample_temperature(float x, float z) const;
    float sample_humidity(float x, float z) const;

    // Coast humidity (climate plan step 2): humidity = kCoastHumidityBase +
    // kCoastHumidityGain * coast + kCoastHumidityGain * (noise - 0.5), where
    // coast is the share of eight rough-height probes below sea level,
    // evaluated on a kCoastCellBlocks grid and bilinearly blended, so
    // coasts read wetter than inland.
    static constexpr int32_t kCoastCellBlocks = 64;
    static constexpr int32_t kCoastProbeNear = 300;
    static constexpr int32_t kCoastProbeFar = 900;
    static constexpr float kCoastHumidityBase = 0.35f;
    static constexpr float kCoastHumidityGain = 0.4f;
    // The warped humidity noise field alone ([0,1]) — the "plus noise" term.
    float humidity_noise_field(float x, float z) const;
    // Rough land height: base elevation plus the ~1000-block detail layer,
    // hilliness-scaled — the cheap estimate the coast probes read.
    float rough_land_height(float x, float z) const;
    // Coast share (0..1) at one grid node: eight probes, four directions at
    // kCoastProbeNear and kCoastProbeFar blocks.
    float coast_at_cell(int32_t cell_x, int32_t cell_z) const;
    // Memoized coast_at_cell — a cell's eight probes are paid once per
    // generator, not once per climate node.
    float coast_cell_cached(int32_t cell_x, int32_t cell_z) const;
    // 3x3-box blur of coast_cell_cached: raw cell values are quantized to
    // eighths, and unblurred neighbours can differ enough to flip the dry
    // threshold across a single cell edge — the ~64-block exclaves. The
    // blur spreads each transition over ~3 cells so humidity (and the
    // biomes gated on it) vary at region scale.
    float coast_cell_blurred(int32_t cell_x, int32_t cell_z) const;
    // Bilinear coast field at a world point, over the blurred cells.
    float coast_field(float x, float z) const;

    // Blend windows are clamped to this half-extent (in nodes). Each node of
    // radius is ~4 blocks of transition on each side of a border (full
    // plateau-to-plateau band of 2R*4 blocks), so 20 = a ~160-block ramp.
    // The per-node window means are computed with a separable 2D prefix pass
    // (O(1) per node); the remaining cost is classifying the (2R+5)^2-biome
    // grid the windows read from once per chunk (~2000 raw climate samples
    // at R=20). The single-point path shares the same clamp so both paths
    // always agree.
    static constexpr int32_t CLIMATE_BLEND_MAX_RADIUS = 20;

    // 3x3 (temperature x humidity) land-biome grid, indexed [temp][hum] with
    // 0 = cold/dry, 1 = neutral, 2 = hot/humid. Cold and hot bands stay
    // Hills; the temperate (neutral-temperature) band is Plains. Adding a
    // biome is a cell entry here plus a BiomeType enum value and a
    // data/biomes.json entry.
    static constexpr BiomeType kLandBiomeGrid[3][3] = {
        //              dry             neutral         humid
        /* cold     */ {BiomeType::Hills,  BiomeType::Hills,  BiomeType::Hills},
        /* neutral  */ {BiomeType::Plains, BiomeType::Plains, BiomeType::Plains},
        /* hot      */ {BiomeType::Hills,  BiomeType::Hills,  BiomeType::Hills},
    };
    BiomeType land_biome_from_grid(float temperature, float humidity) const;
    BiomeType biome_from_climate(float temperature, float humidity, float cont) const;
    // The land biome a hilliness value maps to: Hills above 0.5, Plains
    // below. One rule shared by the column sample, the per-node biome grid
    // and the chunk lattice so no two paths can disagree.
    static BiomeType land_biome_for_hilliness(float hilliness);
    // Mountains needs BOTH the mask and real elevation: the mask alone
    // labels interior valleys and low pockets inside a region as Mountains
    // (they read as plains), while height alone would call tall regular
    // hills mountains. kMountainBiomeMinMask is the low skirt floor — the
    // height gate does the real separating — and kMountainBiomeMinHeight is
    // how far above sea level the column must sit. The desert mask fade has
    // its own copy of the old 0.4 floor (kDesertMountainFadeMin) so the
    // biome gate can sit lower without touching it.
    static constexpr float kMountainBiomeMinMask = 0.15f;
    static constexpr float kMountainBiomeMinHeight = 180.0f;
    static constexpr float kDesertMountainFadeMin = 0.4f;
    // Desert climate mask (climate plan): hot = smoothstep(kDesertTempLow,
    // kDesertTempHigh, temperature), arid = hot — temperature alone decides
    // desert. kDesertBiomeMin is the biome pick; the material pass reads the
    // continuous mask for its edge.
    static constexpr float kDesertTempLow = 0.73f;
    static constexpr float kDesertTempHigh = 0.83f;
    static constexpr float kDesertBiomeMin = 0.5f;
    // Desert border warp: the mask's climate reads are taken at a displaced
    // point — two noise octaves, ~kDesertWarpAmp1 blocks at the ~400-block
    // scale plus ~kDesertWarpAmp2 at the ~60-block scale — so the biome
    // border meanders organically instead of tracing the raw climate
    // contour. Only the mask is warped; out_temperature/out_humidity (the
    // snow/taiga/hilliness inputs) stay on the true point.
    static constexpr float kDesertWarpAmp1 = 150.0f;
    static constexpr float kDesertWarpFreq1 = 0.0025f;  // ~400-block features
    static constexpr float kDesertWarpAmp2 = 25.0f;
    static constexpr float kDesertWarpFreq2 = 0.0167f; // ~60-block features
    // Desert calm (plan step 2): inside the mask the mid/small relief lattices
    // drop to a third of their amplitude, the dry-valley dip fades out, and
    // the 3D shape envelope's strength drops to a tenth (shape_envelope reads
    // the same mask). Dunes (step 3) add their height back on top.
    static constexpr float kDesertReliefCalm = 0.75f;
    static constexpr float kDesertShapeCalm = 0.4f;
    // Snow biomes (climate plan): temperature under kSnowTempMax picks the
    // cold pair — Taiga where humidity also passes kTaigaHumidMin, SnowyPlains
    // otherwise. Hard thresholds on the bilinear climate fields, so the
    // borders follow the same smooth contours as the desert mask.
    // kSnowTempMax is tuned for the plan's ~10-20%-of-land snow target
    // against the lapse-free field: biome temperature no longer dips with
    // height, so the threshold sits well above the raw sine minimum.
    static constexpr float kSnowTempMax = 0.22f;
    static constexpr float kTaigaHumidMin = 0.45f;
    // Climate plan: temperature is a function of latitude — warm toward +Z
    // (south), cold toward −Z, one full cycle every kClimateCycleBlocks —
    // with the latitude itself warped (kClimateLatWarp*: ~1000 blocks on
    // ~2500-block features plus ~150 on ~400) so the bands meander
    // north-south, plus a small noise wobble (kClimateWobbleAmp, on the
    // ~8000-block climate_temp_scale field) so band edges wiggle along the
    // band, minus a lapse with height. Z = 0 starts mild; the hottest line
    // is +7500, coldest −7500.
    static constexpr float kClimateCycleBlocks = 30000.0f;
    static constexpr float kClimateWobbleAmp = 0.04f;
    static constexpr float kClimateLatWarpAmp1 = 1000.0f; // ~2500-block features
    static constexpr float kClimateLatWarpFreq1 = 0.0004f;
    static constexpr float kClimateLatWarpAmp2 = 150.0f;  // ~400-block features
    static constexpr float kClimateLatWarpFreq2 = 0.0025f;
    static constexpr float kTempLapseStart = 60.0f;  // blocks above sea level
    static constexpr float kTempLapseRate = 0.0012f; // per block
    // Dune field (plan step 3): a wind-aligned wave train — a gentle rise
    // into the wind over 3/4 of the wavelength, a steep fall behind — with
    // noise-bent crests, gated by a field noise into dune fields vs flat
    // sand. kDuneHeight is the full-amplitude crest height; the caller
    // scales the result by the desert mask so dunes shrink out before the
    // sand does. Definition lives in chunk_generator_dunes.cpp.
    static constexpr float kDuneSpacing = 80.0f;
    static constexpr float kDuneHeight = 10.0f;
    static constexpr float kDuneBendAmp = 35.0f;
    static constexpr float kDuneBendFreq = 0.006f;
    static constexpr float kDuneWindX = 0.94f;
    static constexpr float kDuneWindZ = 0.34f;
    static constexpr float kDuneFieldFreq = 0.0022f;
    static constexpr float kDuneFieldOffset = 4000.0f;
    // The land biome for a column/node, in the climate plan's rule order:
    // Mountains inside a mountain region AND above the height gate — split
    // into SnowyPeaks (cold), AridPeaks (arid) or Mountains — then the cold
    // pair (Taiga when humid enough, SnowyPlains otherwise) under
    // kSnowTempMax, then Desert where the arid mask is above 0.5, otherwise
    // the hilliness rule. Ocean never appears here — it is the below-sea
    // override applied after the height is built. height is the
    // bedrock-clamped land height; sea_level is params.sea_level; arid is
    // the unfaded hot mask (desert before its mountain/sea fades);
    // temperature and humidity are the lapse-adjusted climate pair it
    // sampled.
    static BiomeType land_biome_at(float hilliness, float mountain, float height,
                                   float sea_level, float arid,
                                   float temperature, float humidity);
    // The macro land warp, shared by the land shape and the hilliness field
    // so both read the same displaced domain.
    void warp_land_point(float x, float z, float& out_x, float& out_z) const;
    // Hilliness in [0,1] at an already-warped land point: broad noise ->
    // smoothstep. Plains are where this is low; it scales only the relief.
    float hilliness_at(float sx, float sz) const;
    // Per-lattice-node land evaluation: one warp feeds the hilliness field
    // and the base+relief height stack, returned together so callers that
    // need both never pay the warp twice. out_mountain is the mountain
    // region mask (0 = normal land, 1 = core), out_desert the hot
    // climate mask faded for terrain shaping (calm, dunes, shape envelope)
    // and out_arid the same mask before those fades — the biome pick reads
    // it so desert climate is not carved out by mountain proximity — and
    // out_temperature/out_humidity the lapse-adjusted climate pair the same
    // node produced.
    void sample_land_raw(float x, float z, float& out_height, float& out_hilliness,
                         float& out_mountain, float& out_desert, float& out_arid,
                         float& out_temperature, float& out_humidity) const;
    // The uncached body of sample_land_raw: the node memo in the wrapper
    // above is what every caller actually pays once per world node.
    void sample_land_raw_compute(float x, float z, float& out_height,
                                 float& out_hilliness, float& out_mountain,
                                 float& out_desert, float& out_arid,
                                 float& out_temperature,
                                 float& out_humidity) const;
    // 4-block-lattice bilinear read of all seven land channels; bit-identical
    // to the chunk-cached lattice path.
    void sample_land_shape(float x, float z, float& out_height, float& out_hilliness,
                           float& out_mountain, float& out_desert, float& out_arid,
                           float& out_temperature, float& out_humidity) const;
    float sample_small_relief(float x, float z) const;
    float sample_mid_relief(float x, float z) const;
    // Unmasked dune height (0..kDuneHeight) at an already-warped land point;
    // sample_land_raw scales it by the desert mask before adding it.
    float dune_height(float sx, float sz) const;
    // Weirdness mask node value: the raw fBm gate at a lattice node (world
    // coords, multiples of ChunkGeneratorLattice::SPACING). The chunk
    // lattice caches these; sample_weirdness bilinear-reads the same four
    // world-anchored nodes per call, so both paths agree bit-for-bit.
    float sample_weirdness_node(float x, float z) const;
    float sample_weirdness(float x, float z) const;

    // -------------------------------------------------------------------------
    // Shape-envelope blending across biome borders
    //
    // Each 4-block lattice node's effective knob (weirdness_size — the only
    // amplification field left) is the arithmetic mean over the biome nodes
    // within climate_blend_radius_nodes (each node of radius = ~4 blocks of
    // transition on each side of a border). A uniform average makes the knob
    // ramp linearly from one biome's plateau to the next across the whole
    // window, so the blend band genuinely widens with the radius — an
    // inverse-distance kernel was tried first and it front-loaded almost the
    // whole transition into the two lattice cells touching the border, which
    // is why large radii still produced a sharp height step there.
    // -------------------------------------------------------------------------
    // Accumulate the blend over a window whose biome at lattice-node offset
    // (di, dj) is returned by `biome_at`. Used by the single-point path
    // (raw samplers). The chunk path computes the same window means with a
    // separable 2D prefix pass over its cached biome grid; both feed the same
    // node values so the two paths agree to within float rounding. A window
    // of radius 0 contains only the center node, so the blended knobs reduce
    // exactly to that node's own biome (no smearing).
    template <typename BiomeAt>
    BiomeAmplification blend_amplitudes(BiomeAt biome_at) const {
        const int32_t R = std::min(std::max(params.climate_blend_radius_nodes, 0),
                                   CLIMATE_BLEND_MAX_RADIUS);
        double s_sum = 0.0;
        double n = 0.0;
        for (int32_t dj = -R; dj <= R; ++dj) {
            for (int32_t di = -R; di <= R; ++di) {
                const BiomeAmplification& a =
                    biome_config.amplification[static_cast<size_t>(biome_at(di, dj))];
                s_sum += static_cast<double>(a.weirdness_size);
                n += 1.0;
            }
        }
        BiomeAmplification out;
        out.weirdness_size = static_cast<float>(s_sum / n);
        return out;
    }
    BiomeType biome_at_node_raw(int32_t nx, int32_t nz) const;
    BiomeAmplification blend_amplification_node(int32_t nx, int32_t nz) const;
    BiomeAmplification blend_amplification_at(int32_t world_x, int32_t world_z) const;
    // Returned by value, not by reference: the blended field is often built as a
    // temporary at the call site, and handing back a reference to it would dangle
    // the moment the full expression ended. The struct is five floats.
    BiomeAmplification amplification_for(BiomeType biome,
                                        const BiomeAmplification& blended) const;
    // Weirdness mask for a column: the raw 2D mask scaled by a gain that
    // grows with hilliness, never allowed below a floor that also grows with
    // it, then clamped to [0, 1] so the shaping strength stays within
    // [shape_strength_min, max]. Plains (hilliness 0) get gain 0.6 and no
    // floor; fully hilly columns get gain 1.0 and a 0.1 floor.
    float amplified_weirdness(float raw_mask, float hilliness) const;

#endif // FARLANDS_CHUNK_GENERATOR_SAMPLING_HPP
