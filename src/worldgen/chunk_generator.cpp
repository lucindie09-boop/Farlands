// The chunk writer: generate_chunk fills one chunk column's worth of blocks from
// the lattices and samplers in chunk_generator_columns.cpp, and hands the uniform
// chunks to the fast path in chunk_generator_terrain.cpp. The header also carries
// the debug accessors that run the same sampling path for comparison.

#include "worldgen/chunk_generator.hpp"
#include "worldgen/chunk_generator_cleanup.hpp"
#include "core/chunk_data.hpp"
#include "worldgen/vegetation_generator.hpp"
#include "worldgen/generation_slice_profile.hpp"

#include <vector>
#include <cmath>
#include <limits>

namespace VoxelEngine {

PerformanceTimer ChunkGenerator::perf_timer;


void ChunkGenerator::generate_chunk(ChunkData& chunk, int32_t chunk_x, int32_t chunk_y, int32_t chunk_z,
                                    const CrossChunkWriter& cross_writer, bool vegetation_enabled) {
    ScopedTimer timer(perf_timer, TimerID::GenerateChunk); GenSliceTimer columns_timer(GenSlice::Columns);
    chunk.clear();

    // Every water fill below tops out at the sea level the terrain was actually
    // generated against: the configured level normally, the squished slice's
    // centre when the test toggle is on (see terrain_squish.hpp). Reading
    // params.sea_level in a squished world would fill every column's slice with
    // water, since the terrain sits at y≈48 and the configured level is 200.
    const float sea_level = squish::sea_level(params);

    int32_t world_x_start = chunk_x * CHUNK_WIDTH;
    int32_t world_y_start = chunk_y * CHUNK_HEIGHT;
    int32_t world_z_start = chunk_z * CHUNK_DEPTH;
    int32_t world_y_end = world_y_start + CHUNK_HEIGHT;

    // Single struct-of-arrays for all per-column data (replaces 7 separate stack arrays).
    ChunkColumn columns[CHUNK_WIDTH][CHUNK_DEPTH];

    float min_height = 1e9f;
    float max_height = -1e9f;

    // ---- Geometry pass (1/3): macro columns + cached weirdness mask ----
    // The land shape (height AND hilliness) is evaluated once on the chunk's
    // 4-block lattice (81 evaluations) instead of 4 per column (~4096),
    // bit-identical to the per-call sampler.
    ChunkGeneratorLattice lattice;
    lattice.build_land_shape(*this, chunk_x, chunk_z);

    // Amplification blend lattice: effective per-node knob after the
    // border blend (see blend_amplitudes). Cheap — the biome windows reuse
    // the cached hilliness nodes plus raw samples only just outside the
    // chunk. With blending disabled (radius 0) it is skipped entirely:
    // every column uses its own biome's knob (amplification_for), so the
    // lattice would only be wasted work. It reads the hilliness nodes, so
    // it must come after build_land_shape.
    const bool blend_enabled = params.climate_blend_radius_nodes > 0;
    if (blend_enabled) {
        lattice.build_amplification(*this, chunk_x, chunk_z);
    }

    for (int32_t x = 0; x < CHUNK_WIDTH; x++) {
        for (int32_t z = 0; z < CHUNK_DEPTH; z++) {
            int32_t wx = world_x_start + x;
            int32_t wz = world_z_start + z;
            // One fused lattice read for the whole column: the same nodes
            // and lerps as the individual accessors, one node_for instead
            // of nine calls.
            ChunkGeneratorLattice::ColumnChannels ch;
            lattice.column_fields(wx, wz, ch);
            const float land_height = ch.land_height;
            const float hilliness = ch.hilliness;
            ColumnSample col = sample_column_from_land(land_height, hilliness,
                                                        ch.mountain, ch.desert,
                                                        ch.arid, ch.temperature,
                                                        ch.humidity);
            const BiomeAmplification blended = blend_enabled
                ? ch.amplification
                : BiomeAmplification{};
            columns[x][z].sample       = col;
            columns[x][z].height       = static_cast<int32_t>(std::round(col.height));
            columns[x][z].biome        = col.biome;
            columns[x][z].water_level  = col.water_level >= 0.0f
                ? static_cast<int32_t>(std::round(col.water_level))
                : -1;
            const BiomeAmplification col_amp = amplification_for(col.biome, blended);
            columns[x][z].weirdness    = amplified_weirdness(
                ch.weirdness, hilliness);
            columns[x][z].weirdness_size = std::max(col_amp.weirdness_size, 0.0f);
            min_height = std::min(min_height, col.height);
            max_height = std::max(max_height, col.height);
        }
    }


    // ---- Chunk-level fast path ----
    // The 3D density surface can only exist within density_margin() of the
    // macro heightmap (displacement = shape * strength * surface_band, and the
    // band is exactly zero beyond the widest biome band in the config,
    // regardless of strength). Chunks entirely outside that band need no
    // lattice, density buffer, or material pass.
    const float shape_margin = density_margin();
    const bool above_terrain = static_cast<float>(world_y_start) >= max_height + shape_margin;
    const bool below_terrain = static_cast<float>(world_y_end) <= min_height - shape_margin;

    if (above_terrain) {
        // No solids possible. Shallow-ocean chunks still carry the sea surface
        // (water tops out at sea_level, well above the sea floor), so fill
        // per-column water; land-only chunks end up all-air.
        // Optimized: use dense buffer to avoid set_block overhead
        thread_local std::vector<BlockID> above_terrain_buffer;
        above_terrain_buffer.resize(static_cast<size_t>(CHUNK_WIDTH) * CHUNK_HEIGHT * CHUNK_DEPTH);
        std::fill(above_terrain_buffer.begin(), above_terrain_buffer.end(), BlockIDs::AIR);
        
        for (int32_t x = 0; x < CHUNK_WIDTH; x++) {
            for (int32_t z = 0; z < CHUNK_DEPTH; z++) {
                const int32_t water_top = columns[x][z].water_level;
                if (water_top < 0 || water_top < world_y_start) continue;
                const int32_t end = std::min(world_y_end - 1, water_top);
                for (int32_t wy = world_y_start; wy <= end; wy++) {
                    int32_t ly = wy - world_y_start;
                    // Generated water is the INERT water block, surface and body
                    // alike: surface_water is deliberately not a fluid state (see
                    // core/block_types.cpp), so a sea or a lake never ticks. Only
                    // water a player pours flows, and it pools against the sea
                    // rather than merging with it — the flowing simulation is the
                    // bucket's, not the world's. Giving both blocks the same
                    // texture, shape and height is why the body can be one id.
                    // The top voxel freezes where the column's climate is cold
                    // enough (water_freezes); the body stays liquid.
                    const bool ice = wy == water_top && water_freezes(
                        world_x_start + x, world_z_start + z,
                        columns[x][z].sample.temperature,
                        water_top - columns[x][z].height);
                    above_terrain_buffer[static_cast<size_t>(x) + static_cast<size_t>(ly) * CHUNK_WIDTH + static_cast<size_t>(z) * CHUNK_WIDTH * CHUNK_HEIGHT] =
                        ice ? BlockIDs::ICE : BlockIDs::SURFACE_WATER;
                }
            }
        }
        chunk.set_data(above_terrain_buffer.data(), CHUNK_VOLUME);
        // Light and fully_solid are the worker lambda's shared tail, which every
        // branch that returns here reaches; the old pre-check had to do them
        // itself only because it returned from the lambda.
        return;
    }

    if (below_terrain) {
        // All density is solid: plain stone over the bedrock base.
        // Optimized: use O(1) fill instead of 32K individual set_block calls
        chunk.fill_blocks(BlockIDs::STONE);
        
        const int32_t bed = params.bedrock_height;
        // Only overwrite the bedrock layer with individual calls
        int32_t bedrock_overlap_start = std::max(0, world_y_start);
        int32_t bedrock_overlap_end   = std::min(bed, world_y_end);
        if (bedrock_overlap_start < bedrock_overlap_end) {
            for (int32_t x = 0; x < CHUNK_WIDTH; x++) {
                for (int32_t z = 0; z < CHUNK_DEPTH; z++) {
                    for (int32_t ly = bedrock_overlap_start - world_y_start;
                         ly < bedrock_overlap_end - world_y_start; ly++) {
                        chunk.set_block(x, ly, z, BlockIDs::BEDROCK);
                    }
                }
            }
        }
        return;
    }

    columns_timer.stop(); GenSliceTimer density_timer(GenSlice::Density);
    // ---- Geometry pass (2/3): signed density field over the chunk plus its
    // vertical apron ----
    // DENSITY_PAD_BOTTOM rows below and DENSITY_PAD_TOP rows above the chunk
    // let the surface pass resolve columns whose ground sits just outside the
    // chunk's own rows — subsurface depth at the top edge and the steepness
    // test's neighbour surfaces at the bottom. The top row still has no row
    // above it, so the surface scan stops one short. Buffers are thread-local
    // so generation workers reuse them across chunks instead of reallocating
    // every call; every cell is fully rewritten each call, so no clearing is
    // needed.
    const int32_t DENSITY_STRIDE_Y =
        CHUNK_HEIGHT + DENSITY_PAD_TOP + DENSITY_PAD_BOTTOM;
    thread_local std::vector<float> density_buf;
    density_buf.resize(static_cast<size_t>(CHUNK_WIDTH) * DENSITY_STRIDE_Y * CHUNK_DEPTH);
    auto dens = [&](int32_t x, int32_t iy, int32_t z) -> float& {
        return density_buf[(static_cast<size_t>(x) * DENSITY_STRIDE_Y + iy) * CHUNK_DEPTH + z];
    };

    // ---- Shape noise lattice ----
    // The 3D shape field is sampled once per world-aligned 4x4x4 lattice node
    // and trilinearly interpolated per voxel below. This is bit-identical to
    // sample_shape_3d_interp(), keeping the chunk grid and any single-point
    // density query in exact agreement. x/z carry one apron node on each side
    // (stored index = node offset + 1) so compute_apron_surfaces can evaluate
    // the STEEP_RADIUS ring outside the chunk through the same lattice; y has
    // no apron — every consumer reads the same padded band.
    constexpr int32_t SPACING = SHAPE_LATTICE_SPACING;
    constexpr int32_t LATTICE_X = CHUNK_WIDTH / SPACING + 3;
    constexpr int32_t LATTICE_Y = DENSITY_STRIDE_Y / SPACING + 1;
    constexpr int32_t LATTICE_Z = CHUNK_DEPTH / SPACING + 3;
    thread_local std::vector<float> shape_lattice;
    shape_lattice.resize(static_cast<size_t>(LATTICE_X) * LATTICE_Y * LATTICE_Z);
    auto lat = [&](int32_t sx, int32_t gy, int32_t sz) -> float& {
        return shape_lattice[(static_cast<size_t>(sx) * LATTICE_Y + gy) * LATTICE_Z + sz];
    };

    for (int32_t sx = 0; sx < LATTICE_X; sx++) {
        for (int32_t gy = 0; gy < LATTICE_Y; gy++) {
            for (int32_t sz = 0; sz < LATTICE_Z; sz++) {
                lat(sx, gy, sz) = sample_shape_3d(
                    static_cast<float>(world_x_start + (sx - 1) * SPACING),
                    static_cast<float>(world_y_start - DENSITY_PAD_BOTTOM + gy * SPACING),
                    static_cast<float>(world_z_start + (sz - 1) * SPACING));
            }
        }
    }

    // Every column's density goes through fill_density_column — the same
    // routine compute_apron_surfaces uses for the ring outside the chunk —
    // writing straight into the padded buffer (fixed x/z, iy strides
    // CHUNK_DEPTH). lattice_origin is one spacing left of the chunk so the
    // stored apron nodes resolve as indices 0..LATTICE_X-1.
    const int32_t shape_origin_x = world_x_start - SPACING;
    const int32_t shape_origin_z = world_z_start - SPACING;
    const int32_t band_y0 = world_y_start - DENSITY_PAD_BOTTOM;
    for (int32_t x = 0; x < CHUNK_WIDTH; x++) {
        for (int32_t z = 0; z < CHUNK_DEPTH; z++) {
            const ChunkColumn& col = columns[x][z];
            const ShapeEnvelope shape_env =
                shape_envelope(col.weirdness, col.weirdness_size,
                               col.sample.desert);
            fill_density_column(col.sample, shape_env,
                                world_x_start + x, world_z_start + z,
                                shape_origin_x, shape_origin_z, band_y0,
                                shape_lattice.data(), LATTICE_Y, LATTICE_Z,
                                density_buf.data() +
                                    (static_cast<size_t>(x) * DENSITY_STRIDE_Y) * CHUNK_DEPTH + z,
                                CHUNK_DEPTH, DENSITY_STRIDE_Y);
        }
    }

    // ---- Geometry pass (3/3): locate the topmost density surface per column ----
    // Vegetation and the material pass need the *actual* (density) surface, not
    // the macro heightmap value. The scan covers the whole padded band, so a
    // surface just above the chunk's top or just below its bottom still
    // resolves — the material pass needs it for subsurface depth at the edges
    // and the steepness test needs it for neighbour columns. The top buffer
    // row has no row above it, so it cannot be a transition and the scan stops
    // one short; -1 then means "no surface inside the band".
    for (int32_t x = 0; x < CHUNK_WIDTH; x++) {
        for (int32_t z = 0; z < CHUNK_DEPTH; z++) {
            int32_t surface = -1;
            for (int32_t iy = DENSITY_STRIDE_Y - 2; iy >= 0; iy--) {
                if (dens(x, iy, z) > 0.0f && dens(x, iy + 1, z) <= 0.0f) {
                    surface = world_y_start - DENSITY_PAD_BOTTOM + iy;
                    break;
                }
            }
            columns[x][z].surface_y = surface;
        }
    }

    // ---- Near-water detection (post-density) ----
    // 2-pass scanline Manhattan distance transform.  Seeded from the actual
    // density surface_y so that columns whose 3D noise pushed terrain below
    // sea level are treated as water, and columns near *actual* water get
    // near_water = true (wet sand, etc.).  The old pre-density version used
    // macro height and missed shoreline detail.
    constexpr int32_t INF_DIST = 999;
    int32_t dist[CHUNK_WIDTH][CHUNK_DEPTH];

    for (int32_t x = 0; x < CHUNK_WIDTH; x++) {
        for (int32_t z = 0; z < CHUNK_DEPTH; z++) {
            const ChunkColumn& col = columns[x][z];
            const int32_t wt = col.water_level >= 0
                ? col.water_level
                : (col.surface_y >= 0 && col.surface_y < sea_level
                   ? static_cast<int32_t>(sea_level) : -1);
            const bool is_water = wt >= 0 && col.surface_y >= 0 && col.surface_y < wt;
            dist[x][z] = is_water ? 0 : INF_DIST;
        }
    }

    for (int32_t x = 0; x < CHUNK_WIDTH; x++) {
        for (int32_t z = 0; z < CHUNK_DEPTH; z++) {
            if (dist[x][z] == 0) continue;
            int32_t best = dist[x][z];
            if (x > 0)             best = std::min(best, dist[x-1][z] + 1);
            if (z > 0)             best = std::min(best, dist[x][z-1] + 1);
            dist[x][z] = best;
        }
    }
    for (int32_t x = CHUNK_WIDTH - 1; x >= 0; x--) {
        for (int32_t z = CHUNK_DEPTH - 1; z >= 0; z--) {
            if (dist[x][z] == 0) continue;
            int32_t best = dist[x][z];
            if (x < CHUNK_WIDTH - 1)  best = std::min(best, dist[x+1][z] + 1);
            if (z < CHUNK_DEPTH - 1)  best = std::min(best, dist[x][z+1] + 1);
            dist[x][z] = best;

            if (dist[x][z] > 0 && dist[x][z] <= 1) {
                columns[x][z].near_water = true;
            }
        }
    }

    density_timer.stop(); GenSliceTimer materials_timer(GenSlice::Materials);
    const int32_t top_wy = static_cast<int32_t>(std::ceil(max_height + shape_margin));

    // ---- Steepness-check neighbour surfaces ----
    // The drop test reads the real density surface of every column within
    // STEEP_RADIUS, across chunk edges included. Interior cells come straight
    // from this chunk's surface pass (sentinel when the padded band saw no
    // transition, same rule the material pass used); the exterior ring is
    // evaluated once here through the same column sample and shape lattice,
    // so it agrees with what the owning chunk computes.
    int32_t neighbor_surfaces[CHUNK_WIDTH + 2 * STEEP_RADIUS]
                             [CHUNK_DEPTH + 2 * STEEP_RADIUS];
    for (int32_t a = 0; a < CHUNK_WIDTH + 2 * STEEP_RADIUS; a++) {
        for (int32_t b = 0; b < CHUNK_DEPTH + 2 * STEEP_RADIUS; b++) {
            const int32_t lx = a - STEEP_RADIUS;
            const int32_t lz = b - STEEP_RADIUS;
            if (lx < 0 || lx >= CHUNK_WIDTH || lz < 0 || lz >= CHUNK_DEPTH) {
                continue;
            }
            const int32_t s = columns[lx][lz].surface_y;
            neighbor_surfaces[a][b] = s >= 0 ? s
                : (dens(lx, DENSITY_STRIDE_Y - 1, lz) > 0.0f
                       ? SURFACE_ABOVE_BAND : SURFACE_BELOW_BAND);
        }
    }
    // The apron ring is read only through the steepness check, which only
    // runs for columns within STEEP_RADIUS of the edge AND only when such a
    // column's surface lands in the material paint window. Chunks that fail
    // that test (deep slices, or a surface band that stops short of the
    // border) skip ~270 apron column samples; the exterior grid cells stay
    // unread because no skin pass will ask for them.
    bool apron_needed = false;
    const int32_t paint_top = world_y_end - 1 + MAX_SUB_DEPTH;
    for (int32_t x = 0; x < CHUNK_WIDTH && !apron_needed; x++) {
        for (int32_t z = 0; z < CHUNK_DEPTH && !apron_needed; z++) {
            if (x >= STEEP_RADIUS && x < CHUNK_WIDTH - STEEP_RADIUS &&
                z >= STEEP_RADIUS && z < CHUNK_DEPTH - STEEP_RADIUS) {
                continue;
            }
            const int32_t sy = columns[x][z].surface_y;
            if (sy >= world_y_start && sy <= paint_top) apron_needed = true;
        }
    }
    if (apron_needed) {
        compute_apron_surfaces(neighbor_surfaces, lattice,
                               shape_lattice.data(), LATTICE_Y, LATTICE_Z,
                               shape_origin_x, shape_origin_z, band_y0,
                               world_x_start, world_z_start);
    }

    // ---- Material pass: solid geometry first, materials second ----
    // The per-column skins and the voxel fill live in
    // chunk_generator_materials.cpp; this call hands it the padded density
    // field (row 0 sits DENSITY_PAD_BOTTOM below the chunk's bottom) and the
    // resolved neighbour-surface grid.
    // Optimized: build into a dense buffer first, then use set_data() to avoid
    // palette upgrade thrashing from thousands of set_block() calls.
    thread_local std::vector<BlockID> dense_buffer;
    dense_buffer.resize(static_cast<size_t>(CHUNK_WIDTH) * CHUNK_HEIGHT * CHUNK_DEPTH);

    materialize_chunk_blocks(dense_buffer.data(), columns, density_buf.data(),
                             DENSITY_STRIDE_Y, DENSITY_PAD_BOTTOM,
                             neighbor_surfaces,
                             world_x_start, world_y_start, world_z_start,
                             top_wy, sea_level);

    // Isolated-voxel scan, thin-water-sheet repair and water gap flood fill.
    cleanup_generated_columns(dense_buffer.data(), density_buf.data(), DENSITY_STRIDE_Y,
                              DENSITY_PAD_BOTTOM,
                              world_y_start, top_wy, sea_level, columns);

    // Bulk build from dense buffer - avoids palette upgrade thrashing
    chunk.set_data(dense_buffer.data(), CHUNK_VOLUME); materials_timer.stop();

    // Place vegetation. Never in a squished world: the terrain fills its one
    // slice to the brim by design, so every tree would grow into the slice above
    // -- which is exactly the slice the squish never generates.
    if (vegetation_enabled && !params.squish_enabled) {
        VegetationGenerator veg; GenSliceTimer veg_timer(GenSlice::Vegetation);
        veg.generate_vegetation(chunk, columns, chunk_x, chunk_z,
                                world_y_start, world_y_end, sea_level,
                                biome_config, vegetation_config, forest_noise,
                                cross_writer);
    }

    // NOTE: compute_section_flags() removed - section_block_count is already correct
    // from set_block calls during generation. No need to rescan all sections.
}

} // namespace VoxelEngine