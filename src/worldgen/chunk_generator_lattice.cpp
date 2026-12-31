// The lattice cache a chunk is generated from: the macro land shape (height
// and hilliness) and the blended amplification knobs of one chunk, each
// sampled once per 4-block node (9x9 over a 32-block chunk) and read back
// per column.
//
// The node values come from ChunkGenerator's own samplers, which is what makes the
// cache and the per-call path agree: a chunk edge meets its neighbour's queries
// without a seam, and the tools that cross-check one against the other compare
// bit-identical values (see the *_lattice_debug accessors).
//
// The builders were ChunkGenerator members taking the node arrays as parameters;
// they are methods here now, reading the generator they are handed.

#include "worldgen/chunk_generator_lattice.hpp"

#include "worldgen/chunk_generator.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace VoxelEngine {

struct ChunkGeneratorLattice::Node ChunkGeneratorLattice::node_for(int32_t world_x,
                                                                  int32_t world_z) const {
    if (world_x == node_wx_ && world_z == node_wz_) {
        return node_cache_;
    }
    // Floor division, not truncation: apron reads (the steepness check's
    // density ring) land left of the chunk origin, where `/` would round the
    // wrong way.
    const int32_t dx = world_x - origin_x_;
    const int32_t dz = world_z - origin_z_;
    const int32_t ix = density_math::lattice_base(dx, SPACING) / SPACING;
    const int32_t iz = density_math::lattice_base(dz, SPACING) / SPACING;
    Node node;
    node.ix = ix;
    node.iz = iz;
    node.fx = static_cast<float>(dx - ix * SPACING) / static_cast<float>(SPACING);
    node.fz = static_cast<float>(dz - iz * SPACING) / static_cast<float>(SPACING);
    node_wx_ = world_x;
    node_wz_ = world_z;
    node_cache_ = node;
    return node;
}

float ChunkGeneratorLattice::land_shape(int32_t world_x, int32_t world_z) const {
    const Node n = node_for(world_x, world_z);
    // land_/hill_/amp_ all carry one apron node of margin: node offset o is
    // stored at o + 1.
    const float v00 = land_[n.ix + 1][n.iz + 1],     v10 = land_[n.ix + 2][n.iz + 1];
    const float v01 = land_[n.ix + 1][n.iz + 2], v11 = land_[n.ix + 2][n.iz + 2];
    return ChunkGenerator::lerp(ChunkGenerator::lerp(v00, v10, n.fx),
                                ChunkGenerator::lerp(v01, v11, n.fx), n.fz);
}

float ChunkGeneratorLattice::hilliness(int32_t world_x, int32_t world_z) const {
    const Node n = node_for(world_x, world_z);
    const float v00 = hill_[n.ix + 1][n.iz + 1],     v10 = hill_[n.ix + 2][n.iz + 1];
    const float v01 = hill_[n.ix + 1][n.iz + 2], v11 = hill_[n.ix + 2][n.iz + 2];
    return ChunkGenerator::lerp(ChunkGenerator::lerp(v00, v10, n.fx),
                                ChunkGenerator::lerp(v01, v11, n.fx), n.fz);
}

float ChunkGeneratorLattice::mountain(int32_t world_x, int32_t world_z) const {
    const Node n = node_for(world_x, world_z);
    const float v00 = mount_[n.ix + 1][n.iz + 1],     v10 = mount_[n.ix + 2][n.iz + 1];
    const float v01 = mount_[n.ix + 1][n.iz + 2], v11 = mount_[n.ix + 2][n.iz + 2];
    return ChunkGenerator::lerp(ChunkGenerator::lerp(v00, v10, n.fx),
                                ChunkGenerator::lerp(v01, v11, n.fx), n.fz);
}

float ChunkGeneratorLattice::desert(int32_t world_x, int32_t world_z) const {
    const Node n = node_for(world_x, world_z);
    const float v00 = desert_[n.ix + 1][n.iz + 1],     v10 = desert_[n.ix + 2][n.iz + 1];
    const float v01 = desert_[n.ix + 1][n.iz + 2], v11 = desert_[n.ix + 2][n.iz + 2];
    return ChunkGenerator::lerp(ChunkGenerator::lerp(v00, v10, n.fx),
                                ChunkGenerator::lerp(v01, v11, n.fx), n.fz);
}

float ChunkGeneratorLattice::arid(int32_t world_x, int32_t world_z) const {
    const Node n = node_for(world_x, world_z);
    const float v00 = arid_[n.ix + 1][n.iz + 1],     v10 = arid_[n.ix + 2][n.iz + 1];
    const float v01 = arid_[n.ix + 1][n.iz + 2], v11 = arid_[n.ix + 2][n.iz + 2];
    return ChunkGenerator::lerp(ChunkGenerator::lerp(v00, v10, n.fx),
                                ChunkGenerator::lerp(v01, v11, n.fx), n.fz);
}

float ChunkGeneratorLattice::temperature(int32_t world_x, int32_t world_z) const {
    const Node n = node_for(world_x, world_z);
    const float v00 = temp_[n.ix + 1][n.iz + 1],     v10 = temp_[n.ix + 2][n.iz + 1];
    const float v01 = temp_[n.ix + 1][n.iz + 2], v11 = temp_[n.ix + 2][n.iz + 2];
    return ChunkGenerator::lerp(ChunkGenerator::lerp(v00, v10, n.fx),
                                ChunkGenerator::lerp(v01, v11, n.fx), n.fz);
}

float ChunkGeneratorLattice::humidity(int32_t world_x, int32_t world_z) const {
    const Node n = node_for(world_x, world_z);
    const float v00 = hum_[n.ix + 1][n.iz + 1],     v10 = hum_[n.ix + 2][n.iz + 1];
    const float v01 = hum_[n.ix + 1][n.iz + 2], v11 = hum_[n.ix + 2][n.iz + 2];
    return ChunkGenerator::lerp(ChunkGenerator::lerp(v00, v10, n.fx),
                                ChunkGenerator::lerp(v01, v11, n.fx), n.fz);
}

float ChunkGeneratorLattice::weirdness(int32_t world_x, int32_t world_z) const {
    const Node n = node_for(world_x, world_z);
    const float v00 = weird_[n.ix + 1][n.iz + 1],     v10 = weird_[n.ix + 2][n.iz + 1];
    const float v01 = weird_[n.ix + 1][n.iz + 2], v11 = weird_[n.ix + 2][n.iz + 2];
    return ChunkGenerator::lerp(ChunkGenerator::lerp(v00, v10, n.fx),
                                ChunkGenerator::lerp(v01, v11, n.fx), n.fz);
}

BiomeAmplification ChunkGeneratorLattice::amplification(int32_t world_x, int32_t world_z) const {
    const Node n = node_for(world_x, world_z);
    // amp_ has one apron node of margin: node offset o is stored at o + 1.
    const BiomeAmplification& v00 = amp_[n.ix + 1][n.iz + 1];
    const BiomeAmplification& v10 = amp_[n.ix + 2][n.iz + 1];
    const BiomeAmplification& v01 = amp_[n.ix + 1][n.iz + 2];
    const BiomeAmplification& v11 = amp_[n.ix + 2][n.iz + 2];
    BiomeAmplification out;
    out.weirdness_size =
        ChunkGenerator::lerp(ChunkGenerator::lerp(v00.weirdness_size, v10.weirdness_size, n.fx),
                             ChunkGenerator::lerp(v01.weirdness_size, v11.weirdness_size, n.fx),
                             n.fz);
    return out;
}

void ChunkGeneratorLattice::build_land_shape(const ChunkGenerator& gen, int32_t chunk_x,
                                             int32_t chunk_z) {
    origin_x_ = chunk_x * CHUNK_WIDTH;
    origin_z_ = chunk_z * CHUNK_DEPTH;
    // AMP_NODES wide: chunk nodes plus one apron node per side, stored at
    // offset + 1, so the steepness ring can bilinear-read land shape just
    // outside the chunk instead of paying the per-call sampler per column.
    for (int32_t i = 0; i < AMP_NODES; ++i) {
        for (int32_t j = 0; j < AMP_NODES; ++j) {
            const float x = static_cast<float>(origin_x_ + (i - 1) * SPACING);
            const float z = static_cast<float>(origin_z_ + (j - 1) * SPACING);
            float arid = 0.0f;
            gen.sample_land_raw(x, z, land_[i][j], hill_[i][j], mount_[i][j],
                                desert_[i][j], arid, temp_[i][j], hum_[i][j]);
            arid_[i][j] = arid;
            weird_[i][j] = gen.sample_weirdness_node(x, z);
        }
    }
}

void ChunkGeneratorLattice::build_amplification(const ChunkGenerator& gen, int32_t chunk_x,
                                                int32_t chunk_z) {
    origin_x_ = chunk_x * CHUNK_WIDTH;
    origin_z_ = chunk_z * CHUNK_DEPTH;

    // When every biome carries the same knob the windowed average is that
    // constant everywhere, so the ~1700-node bio grid below would compute a
    // value amplification_for already yields. Fill amp_ with the constant
    // and skip it — bit-identical while the data stays uniform, and the
    // blend still engages the moment a biome's knob differs.
    {
        const float knob = gen.biome_config.amplification[0].weirdness_size;
        bool uniform = true;
        for (size_t i = 1; i < gen.biome_config.amplification.size(); ++i) {
            uniform = uniform &&
                      gen.biome_config.amplification[i].weirdness_size == knob;
        }
        if (uniform) {
            for (int32_t j = 0; j < AMP_NODES; ++j) {
                for (int32_t i = 0; i < AMP_NODES; ++i) {
                    amp_[i][j].weirdness_size = knob;
                }
            }
            return;
        }
    }

    // Blend windows extend up to climate_blend_radius_nodes nodes beyond the
    // amp grid; biome values inside come from the cached land-shape hilliness
    // nodes, just outside from the raw sampler (bit-identical node values).
    // The amp grid itself is AMP_NODES wide: chunk nodes plus one apron node
    // per side for the steepness check's density ring.
    const int32_t R = std::min(std::max(gen.params.climate_blend_radius_nodes, 0),
                               ChunkGenerator::CLIMATE_BLEND_MAX_RADIUS);
    const int32_t EXT = AMP_NODES + 2 * R;
    constexpr int32_t MAX_EXT = 2 * ChunkGenerator::CLIMATE_BLEND_MAX_RADIUS + AMP_NODES;
    // bio_grid[i][j] holds the biome at node offset (i - 1 - R, j - 1 - R):
    // index 0 is the leftmost node any amp window can reach.
    BiomeType bio_grid[MAX_EXT][MAX_EXT];
    for (int32_t j = 0; j < EXT; ++j) {
        for (int32_t i = 0; i < EXT; ++i) {
            const int32_t nxi = i - 1 - R;   // node offset, -1-R .. NODES+R
            const int32_t nzj = j - 1 - R;
            const int32_t wx = origin_x_ + nxi * SPACING;
            const int32_t wz = origin_z_ + nzj * SPACING;
            // hill_/mount_ cover node offsets -1..NODES (the apron ring
            // included), so only nodes past that reach the raw sampler.
            if (nxi >= -1 && nxi <= NODES &&
                nzj >= -1 && nzj <= NODES) {
                bio_grid[i][j] = ChunkGenerator::land_biome_at(
                    hill_[nxi + 1][nzj + 1], mount_[nxi + 1][nzj + 1],
                    land_[nxi + 1][nzj + 1], gen.params.sea_level,
                    arid_[nxi + 1][nzj + 1],
                    temp_[nxi + 1][nzj + 1], hum_[nxi + 1][nzj + 1]);
            } else {
                bio_grid[i][j] = gen.biome_at_node_raw(wx, wz);
            }
        }
    }

    // Per-node window means via a separable 2D prefix sum: each (2R+1)^2
    // window is then O(1) (4 corner reads) instead of O((2R+1)^2), so raising
    // the radius no longer multiplies the per-chunk window work. Values agree
    // with the single-point path to within float rounding (same node values,
    // different summation order). The bio grid is indexed [i][j] = [x][z], so
    // the prefix is laid out x-major to match the window reads.
    if (R == 0) {
        // Radius 0 = the node's own biome exactly (no prefix arithmetic).
        for (int32_t j = 0; j < AMP_NODES; ++j) {
            for (int32_t i = 0; i < AMP_NODES; ++i) {
                const size_t ix = static_cast<size_t>(bio_grid[i][j]);
                amp_[i][j] = gen.biome_config.amplification[ix];
            }
        }
        return;
    }

    const int32_t W = EXT + 1;
    const int32_t window = 2 * R + 1;
    const double inv_window = 1.0 / (static_cast<double>(window) * static_cast<double>(window));
    std::vector<double> ps(static_cast<size_t>(W) * W, 0.0);
    for (int32_t j = 0; j < EXT; ++j) {
        for (int32_t i = 0; i < EXT; ++i) {
            const BiomeAmplification& a =
                gen.biome_config.amplification[static_cast<size_t>(bio_grid[i][j])];
            const size_t idx = static_cast<size_t>(j + 1) * W + static_cast<size_t>(i + 1);
            ps[idx] = ps[static_cast<size_t>(j) * W + static_cast<size_t>(i + 1)]
                    + ps[static_cast<size_t>(j + 1) * W + static_cast<size_t>(i)]
                    - ps[static_cast<size_t>(j) * W + static_cast<size_t>(i)]
                    + static_cast<double>(a.weirdness_size);
        }
    }
    // amp_[i][j] is node offset (i-1, j-1); its window covers bio offsets
    // (i-1-R .. i-1+R), i.e. bio_grid columns i .. i+2R.
    for (int32_t j = 0; j < AMP_NODES; ++j) {
        for (int32_t i = 0; i < AMP_NODES; ++i) {
            const size_t x1 = static_cast<size_t>(i);
            const size_t y1 = static_cast<size_t>(j);
            const size_t x2 = x1 + static_cast<size_t>(window);
            const size_t y2 = y1 + static_cast<size_t>(window);
            const auto at = [&](size_t x, size_t y) {
                return y * static_cast<size_t>(W) + x;
            };
            const double ss = ps[at(x2, y2)] - ps[at(x1, y2)] - ps[at(x2, y1)] + ps[at(x1, y1)];
            amp_[i][j].weirdness_size = static_cast<float>(ss * inv_window);
        }
    }
}

void ChunkGeneratorLattice::column_fields(int32_t world_x, int32_t world_z,
                                          ColumnChannels& out) const {
    const Node n = node_for(world_x, world_z);
    // Every channel lerps the same four corners with the same node offsets
    // and lerp order as its accessor above — copy them verbatim or the
    // digest test will disagree.
    const int32_t i0 = n.ix + 1;
    const int32_t j0 = n.iz + 1;
    const auto bilerp = [&](const auto& grid) {
        const float v00 = grid[i0][j0],     v10 = grid[i0 + 1][j0];
        const float v01 = grid[i0][j0 + 1], v11 = grid[i0 + 1][j0 + 1];
        return ChunkGenerator::lerp(ChunkGenerator::lerp(v00, v10, n.fx),
                                    ChunkGenerator::lerp(v01, v11, n.fx), n.fz);
    };
    out.land_height = bilerp(land_);
    out.hilliness = bilerp(hill_);
    out.mountain = bilerp(mount_);
    out.desert = bilerp(desert_);
    out.arid = bilerp(arid_);
    out.temperature = bilerp(temp_);
    out.humidity = bilerp(hum_);
    out.weirdness = bilerp(weird_);
    const BiomeAmplification& a00 = amp_[i0][j0];
    const BiomeAmplification& a10 = amp_[i0 + 1][j0];
    const BiomeAmplification& a01 = amp_[i0][j0 + 1];
    const BiomeAmplification& a11 = amp_[i0 + 1][j0 + 1];
    out.amplification.weirdness_size =
        ChunkGenerator::lerp(ChunkGenerator::lerp(a00.weirdness_size, a10.weirdness_size, n.fx),
                             ChunkGenerator::lerp(a01.weirdness_size, a11.weirdness_size, n.fx),
                             n.fz);
}

} // namespace VoxelEngine
