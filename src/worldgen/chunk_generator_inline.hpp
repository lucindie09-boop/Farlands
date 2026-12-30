// Out-of-class `inline` bodies for the density/sampling members declared in
// chunk_generator.hpp: the shape-field samplers, both sample_terrain_density
// overloads, the shaped-column density and density_margin.
//
// This file is included at the BOTTOM of chunk_generator.hpp, after the class
// definition, and must never be included anywhere else: defining members of a
// complete ChunkGenerator is the whole point of the placement. The
// definitions are `inline`, exactly as they were inside the class body, so
// nothing about inlining or codegen changes — only where the source is
// written. Same pattern as core/chunk_map_inline.hpp.

#ifndef FARLANDS_CHUNK_GENERATOR_HPP
#error "chunk_generator_inline.hpp is included at the bottom of chunk_generator.hpp; include that instead"
#endif

namespace VoxelEngine {

// Signed, normalized 3D fBm (FastNoise::fbm_3d already normalizes by the
// amplitude sum so octave-count changes do not shift overall height).
// Anisotropic: vertical frequency is higher so the field produces shelves
// without making the horizontal terrain too busy. This is the LATTICE NODE
// sampler — call sample_shape_3d_interp for the actual field.
inline float ChunkGenerator::sample_shape_3d(float x, float y, float z) const {
    // Displace the sample point in the horizontal plane before reading
    // the field: a light 2D domain warp (the same recursive scheme as the
    // macro height warp, at much smaller scale) so the craggy micro-detail
    // curves with the terrain instead of reading as static noise. Vertical
    // shelves are preserved: only x/z are warped. ~250-block warp wavelength
    // with anisotropic amplitudes (params.shape_warp_amp_x/z) vs the ~38-block
    // shape features: small enough to shear and orient the craggy detail
    // without smearing it into blobs.
    float wx1 = density_noise.noise_2d(x * 0.004f, z * 0.004f) * params.shape_warp_amp_x;
    float wz1 = density_noise.noise_2d((x + 5000.0f) * 0.004f, (z + 5000.0f) * 0.004f) * params.shape_warp_amp_z;
    x += wx1;
    z += wz1;
    return density_noise.fbm_3d(
        x, y * SHAPE_Y_ANISOTROPY, z, 3, 0.5f, SHAPE_FREQUENCY);
}

// Canonical 3D shape field query: trilinear interpolation of the
// world-aligned 4x4x4 lattice. Chunk generation precomputes the same
// lattice once per chunk, so single-point queries agree bit-for-bit with
// the generated block grid (no seam can appear between the two paths).
inline float ChunkGenerator::sample_shape_3d_interp(int32_t world_x, int32_t world_y, int32_t world_z) const {
    constexpr int32_t SP = SHAPE_LATTICE_SPACING;
    const int32_t x0 = lattice_base(world_x);
    const int32_t y0 = lattice_base(world_y);
    const int32_t z0 = lattice_base(world_z);
    const float inv_sp = 1.0f / static_cast<float>(SP);
    const float fx = static_cast<float>(world_x - x0) * inv_sp;
    const float fy = static_cast<float>(world_y - y0) * inv_sp;
    const float fz = static_cast<float>(world_z - z0) * inv_sp;
    const float lx = static_cast<float>(x0);
    const float ly = static_cast<float>(y0);
    const float lz = static_cast<float>(z0);
    const float step = static_cast<float>(SP);
    return trilinear_interp(
        sample_shape_3d(lx,         ly,         lz),
        sample_shape_3d(lx + step,  ly,         lz),
        sample_shape_3d(lx,         ly + step,  lz),
        sample_shape_3d(lx + step,  ly + step,  lz),
        sample_shape_3d(lx,         ly,         lz + step),
        sample_shape_3d(lx + step,  ly,         lz + step),
        sample_shape_3d(lx,         ly + step,  lz + step),
        sample_shape_3d(lx + step,  ly + step,  lz + step),
        fx, fy, fz);
}

// Signed density at a world point. >0 solid, <=0 air. `weirdness` is
// cached per column by the chunk generator (see generate_chunk) and
// clamped to [0,1] here so strength stays in [SHAPE_STRENGTH_MIN, MAX];
// `weirdness_size` is that column's envelope scale (1.0 = neutral).
inline float ChunkGenerator::sample_terrain_density(int32_t world_x, int32_t world_y, int32_t world_z,
                                                    const ColumnSample& column, float weirdness,
                                                    float weirdness_size) const {
    // Existing terrain remains the macro surface.
    const float delta = column.height - static_cast<float>(world_y);
    const ShapeEnvelope env = shape_envelope(weirdness, weirdness_size,
                                             column.desert);
    // Centred (signed) 3D shape noise — NOT a ridged/absolute field, which
    // would shift the average height instead of displacing the boundary.
    const float shape = sample_shape_3d_interp(world_x, world_y, world_z);
    return density_from_shape(delta, env.strength, shape, env.band_inner, env.band_outer);
}

inline float ChunkGenerator::density_margin() const {
    if (params.squish_enabled) return squish::margin(params);
    float outer = SURFACE_BAND_OUTER;
    for (const BiomeAmplification& a : biome_config.amplification) {
        outer = std::max(outer, SURFACE_BAND_OUTER * std::max(a.weirdness_size, 0.0f));
    }
    return outer + DENSITY_MARGIN_SLACK;
}

// Signed density at a world point (macro surface + 3D deformation).
// >0 solid, <=0 air. Unlike the cached-weirdness overload used by the
// chunk generator, this recomputes the weirdness mask per call (driven by
// the column's hilliness, with the shape-envelope size from its effective
// amplification: its own biome's knob when the blend radius is 0, the
// blended field on land otherwise).
inline float ChunkGenerator::sample_terrain_density(int32_t world_x, int32_t world_y, int32_t world_z,
                                                    const ColumnSample& column) const {
    const BiomeAmplification blended = blend_amplification_at(world_x, world_z);
    const BiomeAmplification amp = amplification_for(column.biome, blended);
    return sample_terrain_density(
        world_x, world_y, world_z, column,
        amplified_weirdness(sample_weirdness(static_cast<float>(world_x),
                                             static_cast<float>(world_z)),
                            column.hilliness),
        amp.weirdness_size);
}

// Density at a world point against a ShapedColumn: one shape-lattice eval
// per call, no climate work — the per-sample cost of a surface march.
inline float ChunkGenerator::sample_shaped_density(int32_t world_x, int32_t world_y, int32_t world_z,
                                                   const ShapedColumn& column) const {
    return sample_terrain_density(world_x, world_y, world_z, column.sample,
                                  column.weirdness, column.weirdness_size);
}

// The per-column density fill generate_chunk and compute_apron_surfaces
// share: delta from the column's macro height plus the trilinear shape field
// over the world-aligned lattice. `lattice` is row-major with node strides
// lattice_y/lattice_z; out[iy * out_stride] receives density row iy, whose
// world y is band_y0 + iy. Keeping this in one place is what makes an apron
// column's density bit-identical to the same column inside its own chunk.
inline void ChunkGenerator::fill_density_column(
        const ColumnSample& column, const ShapeEnvelope& env,
        int32_t world_x, int32_t world_z,
        int32_t lattice_origin_x, int32_t lattice_origin_z, int32_t band_y0,
        const float* lattice, int32_t lattice_y, int32_t lattice_z,
        float* out, int32_t out_stride, int32_t stride_y) const {
    constexpr int32_t SPACING = SHAPE_LATTICE_SPACING;
    // Node indices into the caller's lattice: lattice_origin is the world
    // coordinate of stored node (0, *, 0), so the index is the floored node
    // coordinate divided by the spacing. Both consumers pass an origin one
    // spacing left of their chunk, which keeps apron columns at index >= 0.
    const int32_t dx = world_x - lattice_origin_x;
    const int32_t dz = world_z - lattice_origin_z;
    const int32_t gx = density_math::lattice_base(dx, SPACING) / SPACING;
    const int32_t gz = density_math::lattice_base(dz, SPACING) / SPACING;
    const float fx = static_cast<float>(dx - gx * SPACING) /
                     static_cast<float>(SPACING);
    const float fz = static_cast<float>(dz - gz * SPACING) /
                     static_cast<float>(SPACING);
    const auto lat = [&](int32_t nx, int32_t ny, int32_t nz) -> float {
        return lattice[(static_cast<size_t>(nx) * lattice_y + ny) * lattice_z + nz];
    };
    for (int32_t iy = 0; iy < stride_y; iy++) {
        const float delta = column.height -
            static_cast<float>(band_y0 + iy);
        // Outside the column's shape band the envelope is exactly zero and
        // density_from_shape returns delta, so the 8-tap interpolation cannot
        // change the value: skip it.
        if (std::abs(delta) >= env.band_outer) {
            out[static_cast<size_t>(iy) * out_stride] = delta;
            continue;
        }
        const int32_t cy = std::min(iy / SPACING, lattice_y - 2);
        const float fy = static_cast<float>(iy - cy * SPACING) / static_cast<float>(SPACING);
        const float shape = trilinear_interp(
            lat(gx,     cy,     gz),     lat(gx + 1, cy,     gz),
            lat(gx,     cy + 1, gz),     lat(gx + 1, cy + 1, gz),
            lat(gx,     cy,     gz + 1), lat(gx + 1, cy,     gz + 1),
            lat(gx,     cy + 1, gz + 1), lat(gx + 1, cy + 1, gz + 1),
            fx, fy, fz);
        out[static_cast<size_t>(iy) * out_stride] = density_from_shape(
            delta, env.strength, shape, env.band_inner, env.band_outer);
    }
}

} // namespace VoxelEngine
