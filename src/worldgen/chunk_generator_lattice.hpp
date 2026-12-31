#ifndef FARLANDS_CHUNK_GENERATOR_LATTICE_HPP
#define FARLANDS_CHUNK_GENERATOR_LATTICE_HPP

// The cache a chunk column is read from: the macro land shape (height and
// hilliness), and the blended amplification knobs of one chunk, each sampled
// once per 4-block node (9x9 over a 32-block chunk) and bilinearly read back
// per column.
//
// The node values come from ChunkGenerator's own samplers, which is what makes the
// cache and the per-call path agree: a chunk edge meets its neighbour's queries
// without a seam, and the tools that cross-check the two compare bit-identical values
// (see the *_lattice_debug accessors). ChunkGenerator is a friend for exactly that
// reason -- the samplers are private, and a lattice filled from anywhere else could
// drift from them.
//
// The builders used to be ChunkGenerator members taking the node arrays as
// parameters; they are methods here now, reading the generator they are handed.

#include "core/chunk_data.hpp"
#include "worldgen/biome_config.hpp"

#include <cstdint>

namespace VoxelEngine {

class ChunkGenerator;

class ChunkGeneratorLattice {
public:
    static constexpr int32_t SPACING = 4;
    static constexpr int32_t NODES = CHUNK_WIDTH / SPACING + 1;
    // amp_ and the land channels cover the chunk's nodes plus one apron node
    // on each side: the steepness check reads blended amplification AND land
    // shape for the density ring just outside the chunk
    // (chunk_generator_apron.cpp). Node offset o is stored at o + 1.
    static constexpr int32_t AMP_NODES = NODES + 2;

    // Filled once per chunk. build_amplification reads the land-shape hilliness
    // nodes, so it comes after build_land_shape.
    void build_land_shape(const ChunkGenerator& gen, int32_t chunk_x, int32_t chunk_z);
    void build_amplification(const ChunkGenerator& gen, int32_t chunk_x, int32_t chunk_z);

    // Bilinear reads at a world column.
    [[nodiscard]] float land_shape(int32_t world_x, int32_t world_z) const;
    [[nodiscard]] float hilliness(int32_t world_x, int32_t world_z) const;
    [[nodiscard]] float mountain(int32_t world_x, int32_t world_z) const;
    [[nodiscard]] float desert(int32_t world_x, int32_t world_z) const;
    // The unfaded hot mask at the same nodes: the biome pick
    // thresholds it (Desert, AridPeaks) where desert would be carved out by
    // the mountain/sea fades.
    [[nodiscard]] float arid(int32_t world_x, int32_t world_z) const;
    // The lapse-adjusted climate pair at the same nodes: the biome rule's
    // cold pair (Taiga/SnowyPlains) reads them alongside desert.
    [[nodiscard]] float temperature(int32_t world_x, int32_t world_z) const;
    [[nodiscard]] float humidity(int32_t world_x, int32_t world_z) const;
    [[nodiscard]] float weirdness(int32_t world_x, int32_t world_z) const;
    [[nodiscard]] BiomeAmplification amplification(int32_t world_x, int32_t world_z) const;

    // The whole per-column read generate_chunk's inner loop makes, in one
    // call: one node_for plus every channel's bilerp, instead of nine
    // separate accessor calls. Each channel keeps its accessor's exact
    // node offsets and lerp order, so the values are bit-identical — the
    // worldgen digest generates through this path and would catch drift.
    struct ColumnChannels {
        float land_height = 0.0f;
        float hilliness = 0.0f;
        float mountain = 0.0f;
        float desert = 0.0f;
        float arid = 0.0f;
        float temperature = 0.0f;
        float humidity = 0.0f;
        float weirdness = 0.0f;
        BiomeAmplification amplification{};
    };
    void column_fields(int32_t world_x, int32_t world_z, ColumnChannels& out) const;

    // Raw nodes, for the callers that bound a cell from its four corners rather
    // than reading a point (the height-range estimate). land_node takes chunk
    // node indices 0..NODES-1; the stored grids have one apron node of margin.
    [[nodiscard]] float land_node(int32_t i, int32_t j) const { return land_[i + 1][j + 1]; }
    [[nodiscard]] const BiomeAmplification& amp_node(int32_t i, int32_t j) const {
        return amp_[i + 1][j + 1];
    }

private:
    // The lattice cell a world column falls in, with the fractions across it.
    // Callers read a whole column's channels back-to-back at the same
    // (world_x, world_z), so the last cell is memoized: eight of nine
    // accessor calls per column skip the floor divisions entirely. The
    // lattice is a per-chunk stack object, so the mutable slot needs no
    // lock and cannot leak across chunks.
    struct Node {
        int32_t ix = 0;
        int32_t iz = 0;
        float fx = 0.0f;
        float fz = 0.0f;
    };

    [[nodiscard]] Node node_for(int32_t world_x, int32_t world_z) const;

    int32_t origin_x_ = 0;
    int32_t origin_z_ = 0;
    float land_[AMP_NODES][AMP_NODES]{};
    float hill_[AMP_NODES][AMP_NODES]{};
    // Mountain region mask at the same nodes: the biome rule reads it
    // (Mountains above kMountainBiomeMin) alongside hilliness.
    float mount_[AMP_NODES][AMP_NODES]{};
    // Hot-and-dry climate mask at the same nodes: the faded copy shapes the
    // terrain (desert calm, dunes, shape envelope) while the biome pick
    // thresholds the unfaded arid_ grid.
    float desert_[AMP_NODES][AMP_NODES]{};
    float arid_[AMP_NODES][AMP_NODES]{};
    // The lapse-adjusted climate pair at the same nodes: the biome rule's
    // cold pair (kSnowTempMax, kTaigaHumidMin) and ColumnSample read them.
    float temp_[AMP_NODES][AMP_NODES]{};
    float hum_[AMP_NODES][AMP_NODES]{};
    // Raw weirdness mask at the same nodes: the mask varies over hundreds
    // of blocks, so the chunk's columns and the apron ring bilinear-read it
    // instead of paying one fBm eval per column. Node values come from
    // ChunkGenerator::sample_weirdness_node, the same eval the per-call
    // sample_weirdness bilinear uses, so the paths agree bit-for-bit.
    float weird_[AMP_NODES][AMP_NODES]{};
    BiomeAmplification amp_[AMP_NODES][AMP_NODES]{};

    mutable int32_t node_wx_ = INT32_MIN;
    mutable int32_t node_wz_ = INT32_MIN;
    mutable Node node_cache_{};
};

} // namespace VoxelEngine

#endif  // FARLANDS_CHUNK_GENERATOR_LATTICE_HPP
