// The steepness check's neighbour surfaces. The drop test needs the real
// density surface of every column within STEEP_RADIUS of the chunk, including
// the ring outside it; computing those per column with find_surface_y costs a
// full column sample plus a surface scan each, which swamped generation once
// the blend radius made each sample expensive. Instead this pass evaluates
// density for the apron ring exactly once, through the same column sample
// and the same world-aligned shape lattice the owning chunk will use, so the
// surfaces agree bit-for-bit with what the neighbour chunk computes for the
// same columns. Interior cells are filled by the caller from the chunk's own
// surface pass; only the exterior ring is evaluated here.

#include "worldgen/chunk_generator.hpp"
#include "worldgen/chunk_generator_lattice.hpp"

#include <algorithm>

namespace VoxelEngine {

void ChunkGenerator::compute_apron_surfaces(
    int32_t (&surfaces)[CHUNK_WIDTH + 2 * STEEP_RADIUS]
                           [CHUNK_DEPTH + 2 * STEEP_RADIUS],
    const ChunkGeneratorLattice& lattice,
    const float* shape_lattice, int32_t lattice_y, int32_t lattice_z,
    int32_t lattice_origin_x, int32_t lattice_origin_z,
    int32_t band_y0,
    int32_t world_x_start, int32_t world_z_start) const {

    constexpr int32_t STRIDE_Y =
        CHUNK_HEIGHT + DENSITY_PAD_TOP + DENSITY_PAD_BOTTOM;
    const int32_t apron_x = world_x_start - STEEP_RADIUS;
    const int32_t apron_z = world_z_start - STEEP_RADIUS;

    for (int32_t a = 0; a < CHUNK_WIDTH + 2 * STEEP_RADIUS; a++) {
        for (int32_t b = 0; b < CHUNK_DEPTH + 2 * STEEP_RADIUS; b++) {
            // Interior cells belong to this chunk's own columns; the caller
            // filled them from the chunk's surface pass.
            if (a >= STEEP_RADIUS && a < STEEP_RADIUS + CHUNK_WIDTH &&
                b >= STEEP_RADIUS && b < STEEP_RADIUS + CHUNK_DEPTH) {
                continue;
            }
            const int32_t nwx = apron_x + a;
            const int32_t nwz = apron_z + b;

            // The same column evaluation the owning chunk runs: the land
            // lattice's bilinear read (bit-identical to the per-call sampler,
            // and the whole reason the lattice carries an apron node — the
            // per-call path costs ~76 noise evaluations per column), the
            // column sample, the blended amplification read off the widened
            // lattice, and the weirdness-driven shape envelope.
            const float land_height = lattice.land_shape(nwx, nwz);
            const float hilliness = lattice.hilliness(nwx, nwz);
            const ColumnSample col = sample_column_from_land(land_height, hilliness,
                                                              lattice.mountain(nwx, nwz),
                                                              lattice.desert(nwx, nwz),
                                                              lattice.arid(nwx, nwz),
                                                              lattice.temperature(nwx, nwz),
                                                              lattice.humidity(nwx, nwz));
            const BiomeAmplification blended = lattice.amplification(nwx, nwz);
            const BiomeAmplification amp = amplification_for(col.biome, blended);
            const float weirdness = amplified_weirdness(
                lattice.weirdness(nwx, nwz), hilliness);
            const ShapeEnvelope env =
                shape_envelope(weirdness, std::max(amp.weirdness_size, 0.0f),
                               col.desert);

            float d[STRIDE_Y];
            fill_density_column(col, env, nwx, nwz,
                                lattice_origin_x, lattice_origin_z, band_y0,
                                shape_lattice, lattice_y, lattice_z,
                                d, 1, STRIDE_Y);

            // Topmost air->solid transition over the padded band; the top
            // row has no row above it, so it cannot be a transition.
            int32_t surface = -1;
            for (int32_t iy = STRIDE_Y - 2; iy >= 0; iy--) {
                if (d[iy] > 0.0f && d[iy + 1] <= 0.0f) {
                    surface = band_y0 + iy;
                    break;
                }
            }
            if (surface < 0) {
                surface = d[STRIDE_Y - 1] > 0.0f ? SURFACE_ABOVE_BAND
                                                : SURFACE_BELOW_BAND;
            }
            surfaces[a][b] = surface;
        }
    }
}

} // namespace VoxelEngine
