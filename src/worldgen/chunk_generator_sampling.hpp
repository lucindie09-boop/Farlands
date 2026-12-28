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

    float sample_continentalness(float x, float z) const;
    // Temperature and humidity share one climate domain warp. The lattice reads
    // both at every node, and calling the two samplers separately warped the
    // same point twice - four redundant noise reads a node.
    void sample_climate_raw(float x, float z, float& out_temperature,
                            float& out_humidity) const;
    void warp_climate_point(float x, float z, float& out_x, float& out_z) const;
    float sample_temperature_raw(float x, float z) const;
    float sample_humidity_raw(float x, float z) const;
    float sample_temperature(float x, float z) const;
    float sample_humidity(float x, float z) const;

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
    float sample_land_shape_raw(float x, float z) const;
    float sample_land_shape(float x, float z, float /*temperature*/, float /*humidity*/) const;
    float sample_small_relief(float x, float z) const;
    float sample_mid_relief(float x, float z) const;
    float sample_weirdness(float x, float z) const;

    // Baked eroded macro-field lookup: the field covering world block
    // (wx, wz), or nullptr when no cache is wired or — in non-blocking mode —
    // the region's bake has not landed. See worldgen/eroded_field_cache.hpp.
    std::shared_ptr<const ErodedField> field_for(int32_t wx, int32_t wz) const;
    // Lake/river water surface in blocks for a column, or -1 for none. Only
    // meaningful while a field is wired; reads the same channels the land
    // shape does so the water sits in the carved channel.
    float field_water_level(int32_t wx, int32_t wz, float terrain_height) const;

    // -------------------------------------------------------------------------
    // Amplification blending across biome borders
    //
    // Each 4-block climate-lattice node's effective knobs (height /
    // weirdness / min_weirdness / weirdness_size) are the arithmetic mean over the biome nodes
    // within climate_blend_radius_nodes (each node of radius = ~4 blocks of
    // transition on each side of a border). A uniform average makes the knobs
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
        double h_sum = 0.0, w_sum = 0.0, m_sum = 0.0, s_sum = 0.0;
        double n = 0.0;
        for (int32_t dj = -R; dj <= R; ++dj) {
            for (int32_t di = -R; di <= R; ++di) {
                const BiomeAmplification& a =
                    biome_config.amplification[static_cast<size_t>(biome_at(di, dj))];
                h_sum += static_cast<double>(a.height);
                w_sum += static_cast<double>(a.weirdness);
                m_sum += static_cast<double>(a.min_weirdness);
                s_sum += static_cast<double>(a.weirdness_size);
                n += 1.0;
            }
        }
        BiomeAmplification out;
        out.height = static_cast<float>(h_sum / n);
        out.weirdness = static_cast<float>(w_sum / n);
        out.min_weirdness = static_cast<float>(m_sum / n);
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
    float amplified_weirdness(float raw_mask, const BiomeAmplification& a) const;

#endif // FARLANDS_CHUNK_GENERATOR_SAMPLING_HPP
