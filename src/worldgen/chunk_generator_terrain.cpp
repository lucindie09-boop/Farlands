// The cheap questions about a chunk that do not need it generated: its height
// range, the surface and subsurface block under a column, and whether the chunk
// is uniformly solid or empty -- the last of which is what lets the writer take
// the fast path in chunk_generator.cpp.

#include "worldgen/chunk_generator.hpp"
#include "worldgen/eroded_field_cache.hpp"

#include <algorithm>
#include <cmath>

namespace VoxelEngine {

// -------------------------------------------------------------------------
// Fast chunk content estimation (for surface-aware generation)
// -------------------------------------------------------------------------
ChunkGenerator::HeightRange ChunkGenerator::get_chunk_height_range(int32_t chunk_x, int32_t chunk_z) const {
    // Baked macro field wired in but this chunk's region still rendering: the
    // lattice below would silently fall back to procedural noise and report
    // bounds for terrain that will never exist, and the band filter would
    // then skip chunks the real terrain does occupy. Report the widest honest
    // range instead — generation blocks on the bake and recomputes anyway.
    if (field_cache_ != nullptr &&
        field_cache_->field_at_try(chunk_x * CHUNK_WIDTH + CHUNK_WIDTH / 2,
                                   chunk_z * CHUNK_DEPTH + CHUNK_DEPTH / 2) == nullptr) {
        return HeightRange{static_cast<float>(params.bedrock_height) + 1.0f,
                           static_cast<float>(WORLD_HEIGHT_Y),
                           static_cast<float>(WORLD_HEIGHT_Y)};
    }
    // Lattice-based: the land-shape and blended-amplification fields are
    // evaluated once on the chunk's 4-block nodes (81 each) and combined per
    // cell. This is ~2x cheaper than the old 5 per-column queries (which each
    // paid the border-blend neighborhood) and covers every column instead of
    // just the corners, so the fast-path classification is both faster and
    // tighter. The final column height is sea + (raw - sea) * amp with both
    // fields bilinearly interpolated between nodes, so within each cell the
    // product is bounded by every (raw x amp) combo of the cell's four
    // corners; ocean columns use the fixed ocean amp. The 3D density
    // shaping can still push the real surface up to density_margin() above or
    // below the macro heightmap (the widest surface band any biome's
    // weirdness_size can produce), so the range is padded by that.
    ChunkGeneratorLattice lattice;
    lattice.build_land_shape(*this, chunk_x, chunk_z);
    lattice.build_climate(*this, chunk_x, chunk_z);
    lattice.build_amplification(*this, chunk_x, chunk_z);

    const BiomeAmplification& ocean_amp =
        biome_config.amplification[static_cast<size_t>(BiomeType::Ocean)];
    // With blending disabled every column uses its own biome's knobs (no
    // field interpolation), so a land biome can appear anywhere inside a
    // cell, not only at its corners. The column knobs then range over all
    // land biomes; include those extremes per cell so the range stays a safe
    // bound (slightly looser, never tighter than reality).
    const bool zero_blend = params.climate_blend_radius_nodes <= 0;
    float land_amp_lo = 1e9f, land_amp_hi = -1e9f;
    if (zero_blend) {
        for (int32_t b = 0; b < static_cast<int32_t>(BiomeType::Count); ++b) {
            if (static_cast<BiomeType>(b) == BiomeType::Ocean) continue;
            const float h = biome_config.amplification[static_cast<size_t>(b)].height;
            land_amp_lo = std::min(land_amp_lo, h);
            land_amp_hi = std::max(land_amp_hi, h);
        }
    }
    float min_h = 1e9f;
    float max_h = -1e9f;
    bool any_ocean_node = false;
    for (int32_t i = 0; i < ChunkGeneratorLattice::NODES - 1; ++i) {
        for (int32_t j = 0; j < ChunkGeneratorLattice::NODES - 1; ++j) {
            const float r0 = lattice.land_node(i, j),         r1 = lattice.land_node(i + 1, j);
            const float r2 = lattice.land_node(i, j + 1),     r3 = lattice.land_node(i + 1, j + 1);
            const float a0 = lattice.amp_node(i, j).height;
            const float a1 = lattice.amp_node(i + 1, j).height;
            const float a2 = lattice.amp_node(i, j + 1).height;
            const float a3 = lattice.amp_node(i + 1, j + 1).height;
            const float r[4] = {r0, r1, r2, r3};
            const float a[4] = {a0, a1, a2, a3};
            if (zero_blend) {
                const float rmin = std::min(std::min(r0, r1), std::min(r2, r3));
                const float rmax = std::max(std::max(r0, r1), std::max(r2, r3));
                const float dlo = rmin - params.sea_level;
                const float dhi = rmax - params.sea_level;
                if (dhi >= 0.0f) {
                    max_h = std::max(max_h, params.sea_level + dhi * land_amp_hi);
                }
                if (dlo >= 0.0f) {
                    min_h = std::min(min_h, params.sea_level + dlo * land_amp_lo);
                }
            }
            for (int ci = 0; ci < 4; ++ci) {
                const float d = r[ci] - params.sea_level;
                // Land columns: interpolated amp lies within the corner amps.
                for (int cj = 0; cj < 4; ++cj) {
                    const float h = params.sea_level + d * a[cj];
                    min_h = std::min(min_h, h);
                    max_h = std::max(max_h, h);
                }
                // Ocean columns (raw below sea level): fixed ocean amp.
                const float ho = params.sea_level + d * ocean_amp.height;
                min_h = std::min(min_h, ho);
                max_h = std::max(max_h, ho);
            }
            if (std::min(std::min(r0, r1), std::min(r2, r3)) < params.sea_level) {
                any_ocean_node = true;
            }
        }
    }
    const float max_water_h = any_ocean_node ? squish::sea_level(params) : -1.0f;
    const float margin = density_margin();
    if (params.squish_enabled) {
        // Everything above is the RAW macro height; the columns were mapped
        // through the saturating squash (see terrain_squish.hpp). Mapping the
        // bound is still a bound -- the map is monotone -- and the padded
        // result is clamped to the kept region because no squished surface can
        // leave it. The clamp writes the invariant down: with the current
        // constants the padded range already fits (half_range + margin =
        // 13*span + 2 against half the region, 16*span), and a future tuning
        // slip should stop here rather than silently widen the band a slice.
        min_h = squish::height(params, min_h);
        max_h = squish::height(params, max_h);
        const float lo = std::max(min_h - margin, squish::slice_bottom(params));
        const float hi = std::min(max_h + margin, squish::slice_top(params) - 1.0f);
        return HeightRange{lo, hi, max_water_h};
    }
    return HeightRange{min_h - margin, max_h + margin, max_water_h};
}

// The climate/blend/weirdness stack find_surface_y runs before its scan,
// evaluated once and handed back whole. The private overload takes the blended
// amplification so a caller that already has it (the chunk lattice) does not
// pay for it twice.
ChunkGenerator::ShapedColumn ChunkGenerator::sample_shaped_column(
        int32_t world_x, int32_t world_z, const BiomeAmplification& blended) const {
    const float x = static_cast<float>(world_x);
    const float z = static_cast<float>(world_z);
    const float t = sample_temperature(x, z);
    const float h = sample_humidity(x, z);
    const ColumnSample column = sample_column_with_climate(
        t, h, sample_land_shape(x, z, t, h), blended);
    const BiomeAmplification amp = amplification_for(column.biome, blended);
    const float weirdness = amplified_weirdness(sample_weirdness(x, z), amp);
    const ShapeEnvelope env = shape_envelope(weirdness, amp.weirdness_size);
    // band_outer carries the search slack too, so it is exactly the ±range
    // find_surface_y scans — and the range a march can restrict itself to.
    return ShapedColumn{column, weirdness, amp.weirdness_size,
                        env.band_outer + DENSITY_MARGIN_SLACK};
}

ChunkGenerator::ShapedColumn ChunkGenerator::sample_shaped_column(int32_t world_x,
                                                                  int32_t world_z) const {
    return sample_shaped_column(world_x, world_z, blend_amplification_at(world_x, world_z));
}

// Real topmost air-to-solid transition for a column, scanning down from above
// the maximum possible density displacement.
int32_t ChunkGenerator::find_surface_y(int32_t world_x, int32_t world_z) const {
    const ShapedColumn shaped = sample_shaped_column(world_x, world_z);
    const ColumnSample& column = shaped.sample;

    // The density surface can only exist within this column's surface band of
    // the macro heightmap (see sample_terrain_density), so scan exactly that
    // band — plus the slack, which keeps a size-0 envelope (band of zero)
    // scannable instead of collapsing to a single sample.
    const float scan_margin = shaped.band_outer;
    const int32_t start_y =
        static_cast<int32_t>(std::ceil(column.height + scan_margin));

    for (int32_t y = start_y;
         y >= static_cast<int32_t>(std::ceil(column.height - scan_margin));
         --y) {
        const float here = sample_shaped_density(world_x, y, world_z, shaped);
        const float above = sample_shaped_density(world_x, y + 1, world_z, shaped);
        if (here > 0.0f && above <= 0.0f) {
            return y;
        }
    }

    return static_cast<int32_t>(column.height);
}

BlockID ChunkGenerator::get_chunk_subsurface_block(int32_t chunk_x, int32_t chunk_z) const {
    int32_t wx = chunk_x * CHUNK_WIDTH;
    int32_t wz = chunk_z * CHUNK_DEPTH;
    // Sample center column for biome
    ColumnSample col = sample_column(wx + CHUNK_WIDTH / 2, wz + CHUNK_DEPTH / 2);
    return get_subsurface_block(col.biome, false);
}

bool ChunkGenerator::generate_fast_path(ChunkData& chunk, int32_t chunk_x, int32_t chunk_y, int32_t chunk_z) {
    const int32_t world_y_start = chunk_y * CHUNK_HEIGHT;
    const int32_t world_y_end = world_y_start + CHUNK_HEIGHT;

    if (world_y_start >= WORLD_HEIGHT_Y || world_y_end <= 0) {
        chunk.clear();
        chunk.propagate_sky_light(nullptr);
        chunk.compute_fully_solid();
        return true;
    }

    // Fast estimation: skip chunks that are entirely air or entirely solid.
    // Runs against this generator's configured params / biome config — no
    // per-call construction (callers keep a configured instance).
    auto height_range = get_chunk_height_range(chunk_x, chunk_z);
    float margin = 3.0f; // safety margin for intra-chunk height variation
    float top_content_h = std::max(height_range.max_h, height_range.max_water_h);

    // Entirely above surface: all air
    if (world_y_start > static_cast<int32_t>(top_content_h + margin)) {
        chunk.clear();
        chunk.propagate_sky_light(nullptr); // sky light = 15 for all air
        chunk.compute_fully_solid();
        return true;
    }

    // Entirely below surface (and below bedrock): all bedrock
    if (world_y_end <= params.bedrock_height) {
        chunk.fill_blocks(BlockIDs::BEDROCK);
        chunk.propagate_sky_light(nullptr); // first block is opaque → all light = 0
        // Without this flag every underground chunk gets a box mesh — the
        // buried-chunk culling relies on fully_solid() to skip invisible chunks.
        chunk.compute_fully_solid();
        return true;
    }

    // Entirely below the surface band: solid subsurface block throughout.
    if (world_y_end < static_cast<int32_t>(height_range.min_h - margin)) {
        BlockID solid_block = get_chunk_subsurface_block(chunk_x, chunk_z);
        chunk.fill_blocks(solid_block);
        chunk.propagate_sky_light(nullptr); // first block is opaque → all light = 0
        // Without this flag every underground chunk gets a box mesh.
        chunk.compute_fully_solid();
        return true;
    }

    return false;
}

bool chunk_would_be_fully_solid_at_column(const ChunkGenerator& gen, int32_t cy,
                                          float column_min_h) {
    const int32_t world_y_start = cy * CHUNK_HEIGHT;
    const int32_t world_y_end = world_y_start + CHUNK_HEIGHT;
    // Out-of-world chunks are never treated as opaque so boundary faces at
    // the world edges still render.
    if (world_y_start >= WORLD_HEIGHT_Y || world_y_end <= 0) {
        return false;
    }
    // Entirely below the bedrock layer: bedrock, which is opaque.
    if (world_y_end <= gen.get_params().bedrock_height) {
        return true;
    }
    // The chunk is entirely below every column's lowest possible surface
    // (macro height − density margin), so full generation would produce
    // solid blocks throughout (the density band is exactly zero there).
    return static_cast<float>(world_y_end) < column_min_h;
}

bool chunk_would_be_fully_solid(const ChunkGenerator& gen, int32_t cx, int32_t cy, int32_t cz) {
    // The range is the only part that costs a sample; a caller that already holds
    // it (WorldUpdater's column cache) asks the overload above and pays nothing.
    const ChunkGenerator::HeightRange range = gen.get_chunk_height_range(cx, cz);
    return chunk_would_be_fully_solid_at_column(gen, cy, range.min_h);
}

} // namespace VoxelEngine
