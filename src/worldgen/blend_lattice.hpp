#ifndef FARLANDS_BLEND_LATTICE_HPP
#define FARLANDS_BLEND_LATTICE_HPP

// A region-sized blended-amplification lattice: the same per-node window means
// ChunkGeneratorLattice::build_amplification computes for one chunk, generalized
// to an arbitrary node rectangle. A coarse grid sampler builds one over the
// region it is about to walk and then reads amplification() per column, paying
// the (2R+1)^2 biome classifications ONCE per region instead of once per column
// — the single-point blend_amplification_at costs ~0.33 ms per call, which is
// ~97% of a shaped column's price (tools/lod_sample_bench.cpp).
//
// Node values come from ChunkGenerator's own private samplers through
// friendship, exactly as ChunkGeneratorLattice's do, so a lattice node and the
// single-point path's node mean agree to within float rounding (same biome
// values, prefix-sum summation order vs sequential). That rounding is the only
// difference: a column sampled through the lattice can land a fraction of a
// float off the exact path's amplification, which no integer surface height
// can see outside measure-zero cases — the bench counts them.

#include "worldgen/biome_config.hpp"

#include <cstdint>
#include <vector>

namespace VoxelEngine {

class ChunkGenerator;

class BlendLattice {
public:
    // The climate lattice's node spacing — the same 4-block grid
    // ChunkGeneratorLattice uses, so a node here IS a node there.
    static constexpr int32_t SPACING = 4;

    // Fills the lattice. Node (i, j) holds the blended amplification at world
    // node (origin_node_x + i*SPACING, origin_node_z + j*SPACING); the origin
    // arguments are node coordinates, i.e. world coordinates that are already
    // multiples of SPACING. The build classifies every biome node the blend
    // windows can reach — (nodes + 2*radius) per axis — so the cost is set by
    // the region plus the blend radius's apron, once.
    void build(const ChunkGenerator& gen, int32_t origin_node_x, int32_t origin_node_z,
               int32_t nodes_x, int32_t nodes_z);

    // Bilinear read at a world column: blend_amplification_at's four-node
    // interpolation over the precomputed node means. The column's lattice cell
    // must lie inside the built range — the low node at
    // lattice_base(wx, SPACING) and the high one a spacing up — so a caller
    // covering world columns [min, max] builds nodes over
    // [lattice_base(min), lattice_base(max) + SPACING].
    [[nodiscard]] BiomeAmplification amplification(int32_t world_x,
                                                   int32_t world_z) const;

    [[nodiscard]] int32_t origin_node_x() const { return origin_node_x_; }
    [[nodiscard]] int32_t origin_node_z() const { return origin_node_z_; }
    [[nodiscard]] int32_t nodes_x() const { return nodes_x_; }
    [[nodiscard]] int32_t nodes_z() const { return nodes_z_; }

private:
    int32_t origin_node_x_ = 0;
    int32_t origin_node_z_ = 0;
    int32_t nodes_x_ = 0;
    int32_t nodes_z_ = 0;
    // Row-major [j * nodes_x_ + i]; node (i, j) is world node
    // (origin_node_x_ + i*SPACING, origin_node_z_ + j*SPACING).
    std::vector<BiomeAmplification> amp_;
};

} // namespace VoxelEngine

#endif // FARLANDS_BLEND_LATTICE_HPP
