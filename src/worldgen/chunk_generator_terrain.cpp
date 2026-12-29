// The cheap questions about a chunk that do not need it generated: its height
// range, the surface and subsurface block under a column, and whether the chunk
// is uniformly solid or empty -- the last of which is what lets the writer take
// the fast path in chunk_generator.cpp.

#include "worldgen/chunk_generator.hpp"

#include <algorithm>
#include <cmath>

namespace VoxelEngine {

// -------------------------------------------------------------------------
// Fast chunk content estimation (for surface-aware generation)
// -------------------------------------------------------------------------
ChunkGenerator::HeightRange ChunkGenerator::get_chunk_height_range(int32_t chunk_x, int32_t chunk_z) const {
    // Lattice-based: the land-shape field (height and hilliness) is evaluated
    // once on the chunk's 4-block nodes (81 each) and combined per cell. This
    // is ~2x cheaper than the old 5 per-column queries and covers every column
    // instead of just the corners, so the fast-path classification is both
    // faster and tighter. The column height IS the land height now — no
    // per-biome amplification remains — and the land field is bilinearly
    // interpolated between nodes, so the node extremes bound every column in
    // the chunk. The 3D density shaping can still push the real surface up to
    // density_margin() above or below the macro heightmap (the widest surface
    // band any biome's weirdness_size can produce), so the range is padded by
    // that.
    ChunkGeneratorLattice lattice;
    lattice.build_land_shape(*this, chunk_x, chunk_z);

    float min_h = 1e9f;
    float max_h = -1e9f;
    for (int32_t i = 0; i < ChunkGeneratorLattice::NODES; ++i) {
        for (int32_t j = 0; j < ChunkGeneratorLattice::NODES; ++j) {
            const float h = lattice.land_node(i, j);
            min_h = std::min(min_h, h);
            max_h = std::max(max_h, h);
        }
    }
    const bool any_ocean_node = min_h < params.sea_level;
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
    float land_height = 0.0f, hilliness = 0.0f;
    sample_land_shape(x, z, land_height, hilliness);
    const ColumnSample column = sample_column_from_land(land_height, hilliness);
    const BiomeAmplification amp = amplification_for(column.biome, blended);
    const float weirdness = amplified_weirdness(sample_weirdness(x, z), hilliness);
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
