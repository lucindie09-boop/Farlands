#ifndef FARLANDS_CHUNK_GENERATOR_HPP
#define FARLANDS_CHUNK_GENERATOR_HPP
#include <functional>
#include "core/terrain_params.hpp"
#include "core/noise.hpp"
#include "core/block_types.hpp"
#include "core/chunk_data.hpp"
#include "core/performance_timer.hpp"
#include "worldgen/biome_config.hpp"
#include "worldgen/biome_search_config.hpp"
#include "worldgen/chunk_generator_lattice.hpp"
#include "worldgen/density_math.hpp"
#include "worldgen/chunk_solidity.hpp"
#include "worldgen/terrain_squish.hpp"
#include "worldgen/vegetation_config.hpp"
#include <atomic>
#include <unordered_map>
#include <utility>
#include <cstdio>
#include <algorithm>
#include <array>
#include <cmath>
#include <random>

namespace VoxelEngine {

// -------------------------------------------------------------------------
// Chunk generator - Minecraft-style procedural terrain generation
// -------------------------------------------------------------------------
class ChunkGenerator {
    // The lattice cache is filled from the private samplers below, which is what
    // keeps the cached chunk path bit-identical to the per-call one.
    friend class ChunkGeneratorLattice;

private:
    FastNoise terrain_noise;
    FastNoise density_noise;    // seed+7000: signed 3D shape field (see sample_shape_3d)
    FastNoise weirdness_noise;  // seed+9000: very-low-frequency 2D shaping gate
    FastNoise temp_noise;          // seed+3000: low-frequency 2D temperature field (~8000-block features)
    FastNoise humidity_noise;      // seed+4000: low-frequency 2D humidity field (~8000-block features)
    FastNoise climate_warp_noise;  // seed+5000: low-frequency 2D displacement for climate sampling
    FastNoise forest_noise;        // seed+11000: ~200-block woods/clearings mask for vegetation

    // Coast-humidity cell memo (climate plan): coast_at_cell costs eight
    // rough-height probes and every climate node on the 64-block cell
    // shares the value, so it is computed once per cell per generator.
    // Generators are thread-confined (thread_local per worker), so the
    // mutable cache needs no lock; set_params clears it.
    mutable std::unordered_map<uint64_t, float> coast_cells_;

    TerrainParams params;
    BiomeConfig biome_config;
    VegetationConfig vegetation_config;
    std::mt19937 rng;
    static PerformanceTimer perf_timer;

public:
    struct ShapedColumn;  // defined with the public sampling API below
    struct ChunkColumn;   // defined with the per-column data below

    struct ColumnSample {
        BiomeType biome;
        float height;
        float water_level;
        bool near_water;
        float land_height;
        // The land shape's hilliness at this column ([0,1]): it chose the
        // biome (Mountains above the mountain-mask threshold, else Hills
        // above 0.5, Plains below) and scaled the relief that produced
        // land_height, and it also drives the 3D-shaping weirdness mask, so
        // the density pass reads it back from here.
        float hilliness;
        // The mountain region mask at this column ([0,1]): above
        // kMountainBiomeMin the biome is Mountains regardless of hilliness.
        float mountain;
        // The hot climate mask at this column ([0,1], faded to zero
        // in mountain regions and near sea level): it shapes the terrain
        // (desert calm, dunes, shape envelope) but no longer picks the
        // biome — `arid` does.
        float desert;
        // The same mask before the mountain/sea fades ([0,1]): the biome
        // pick thresholds it at kDesertBiomeMin, so desert climate reaches
        // into mountain regions (as AridPeaks) instead of being carved out.
        float arid;
        // The lapse-adjusted climate pair at this column ([0,1]): the biome
        // rule's cold pair (kSnowTempMax, kTaigaHumidMin) picked from them,
        // and the material pass reads temperature for its snow rules.
        float temperature;
        float humidity;
    };

private:
    // -------------------------------------------------------------------------
    // Math helpers
    //
    // The bodies live in density_math.hpp so this header keeps its headroom;
    // these forward to them so the member bodies below and the lattice TU's
    // explicit `ChunkGenerator::lerp` keep their spelling (a class-scope using
    // declaration for these is not portable: an overload declared later in the
    // class hides the whole set under MSVC).
    // -------------------------------------------------------------------------
    static float clamp01(float v) { return density_math::clamp01(v); }
    static float smoothstep(float edge0, float edge1, float x) {
        return density_math::smoothstep(edge0, edge1, x);
    }
    static float lerp(float a, float b, float t) { return density_math::lerp(a, b, t); }

    // Largest lattice node coordinate <= v (floor division, negative-safe).
    static constexpr int32_t lattice_base(int32_t v, int32_t spacing) {
        return density_math::lattice_base(v, spacing);
    }

    // Trilinear interpolation over the 8 corners of a lattice cell. Corner
    // order and lerp order are fixed so every consumer (chunk lattice, single
    // point queries) computes bit-identical values.
    static float trilinear_interp(
        float v000, float v100, float v010, float v110,
        float v001, float v101, float v011, float v111,
        float fx, float fy, float fz) {
        return density_math::trilinear_interp(
            v000, v100, v010, v110, v001, v101, v011, v111, fx, fy, fz);
    }

    // Density from its components (macro delta + 3D shape displacement).
    // band_inner/band_outer are the caller's per-column envelope (see
    // shape_envelope): the displacement fades to zero by band_outer, so the
    // surface can never leave that band no matter how large the strength is.
    static float density_from_shape(float delta, float shape_strength, float shape,
                                    float band_inner, float band_outer) {
        return density_math::density_from_shape(
            delta, shape_strength, shape, band_inner, band_outer);
    }

    // -------------------------------------------------------------------------
    // Signed 3D density field
    //
    // The macro heightmap stays the base surface (density = surface_y - y);
    // a normalized 3D fBm field deforms only a band around that surface. The
    // "weirdness" mask (very low frequency 2D) decides where the deformation
    // is strong enough to produce overhangs/shelves vs. mostly-plain terrain.
    // -------------------------------------------------------------------------
    // The surface band bounds how far the real surface can sit from the macro
    // heightmap. Displacement = shape * strength * surface_band, and the band
    // is exactly zero at distance band_outer — so no matter how large the
    // shape strength grows, the surface never leaves the band of the macro
    // height. Both the strength and the band are scaled per column by the
    // biome's weirdness_size knob (see shape_envelope), so the reach is
    // SURFACE_BAND_OUTER * size; density_margin() is that worst case plus
    // slack and is what chunk scheduling pads every height range by.
    static constexpr float SURFACE_BAND_INNER  = 9.0f;
    static constexpr float SURFACE_BAND_OUTER  = 28.0f;
    static constexpr float DENSITY_MARGIN_SLACK = 2.0f;

    // The density field is evaluated this many rows past each vertical edge of
    // the chunk (both multiples of SHAPE_LATTICE_SPACING so the lattice stays
    // world-aligned): rows below let a neighbour column's surface inside this
    // chunk's apron resolve for the steepness test, rows above keep the
    // subsurface depth right for surfaces just over the top edge.
    static constexpr int32_t DENSITY_PAD_TOP = 8;
    static constexpr int32_t DENSITY_PAD_BOTTOM = 4;

    // The steepness check looks this many blocks out from each column. The
    // neighbour surfaces it reads come from a density ring of the same width
    // computed once per chunk (compute_apron_surfaces), so the drop test is
    // exact across chunk edges without a per-column find_surface_y.
    static constexpr int32_t STEEP_RADIUS = 2;

    // The deepest subsurface band the material pass paints under a surface
    // (the 2..5 dirt depth's top end). generate_chunk uses it to skip the
    // apron ring on chunks where no border column can take a skin.
    static constexpr int32_t MAX_SUB_DEPTH = 5;

    // Stand-ins for a neighbour surface the padded band cannot resolve: above
    // the top pad row (solid reaches the top) or below the bottom pad row
    // (no surface in the band at all). Drops computed against them land far
    // outside the steep/patch thresholds.
    static constexpr int32_t SURFACE_ABOVE_BAND = (int32_t{1} << 30);
    static constexpr int32_t SURFACE_BELOW_BAND = -(int32_t{1} << 30);
    static constexpr float SHAPE_FREQUENCY     = 0.026f; // ~38-block horizontal feature scale
    static constexpr float SHAPE_Y_ANISOTROPY  = 1.35f;  // ~0.035 effective vertical scale
    // Remaining tuning — macro/base height, domain-warp amplitudes, the
    // medium (~500-block) and small (~150-block) relief fields, the shape
    // strength range and the weirdness mask thresholds — lives in
    // TerrainParams and loads from data/terrain_config.json (see
    // TerrainParams::load_from_json). Only structural invariants stay
    // constexpr here: the density band, lattice spacing and shape field
    // frequency/anisotropy.

    // The 3D shape noise is stored on a 4x4x4 world-aligned lattice and
    // trilinearly interpolated per voxel. SPACING divides the chunk size, so
    // lattice nodes always land on the same world coordinates on both sides of
    // a chunk boundary — the interpolated field is mathematically identical
    // across chunk seams. Only the noise sampling is coarse; the density field
    // and the final block grid stay full resolution.
    static constexpr int32_t SHAPE_LATTICE_SPACING = 4;

    // Largest lattice node coordinate <= v for the shape lattice.
    static constexpr int32_t lattice_base(int32_t v) {
        return lattice_base(v, SHAPE_LATTICE_SPACING);
    }

    // Per-column 3D-shaping envelope. weirdness_size scales BOTH halves of
    // the shape: how far terrain is displaced (strength) and how many blocks
    // around the macro surface may be altered (the inner/outer band). 1.0 is
    // the neutral envelope from params + SURFACE_BAND_INNER/OUTER; 0 means
    // the zone alters nothing. Defined in chunk_generator_sampling.cpp, whose
    // squish branch is what keeps a squished world inside its one slice.
    struct ShapeEnvelope {
        float strength   = 0.0f;
        float band_inner = 0.0f;
        float band_outer = 0.0f;
    };

    // `desert` is the column's desert mask: inside it the strength drops to
    // kDesertShapeCalm of its value (the band reach is unchanged).
    [[nodiscard]] ShapeEnvelope shape_envelope(float weirdness,
                                              float weirdness_size,
                                              float desert) const;
#include "worldgen/chunk_generator_sampling.hpp"

    // Signed, normalized 3D fBm (FastNoise::fbm_3d already normalizes by the
    // amplitude sum so octave-count changes do not shift overall height).
    // Anisotropic: vertical frequency is higher so the field produces shelves
    // without making the horizontal terrain too busy. This is the LATTICE NODE
    // sampler — call sample_shape_3d_interp for the actual field. Body in
    // chunk_generator_inline.hpp.
    float sample_shape_3d(float x, float y, float z) const;

    // Canonical 3D shape field query: trilinear interpolation of the
    // world-aligned 4x4x4 lattice. Chunk generation precomputes the same
    // lattice once per chunk, so single-point queries agree bit-for-bit with
    // the generated block grid (no seam can appear between the two paths).
    // Body in chunk_generator_inline.hpp.
    float sample_shape_3d_interp(int32_t world_x, int32_t world_y, int32_t world_z) const;

    // Signed density at a world point. >0 solid, <=0 air. `weirdness` is
    // cached per column by the chunk generator (see generate_chunk) and
    // clamped to [0,1] here so strength stays in [SHAPE_STRENGTH_MIN, MAX];
    // `weirdness_size` is that column's envelope scale (1.0 = neutral).
    // Body in chunk_generator_inline.hpp.
    float sample_terrain_density(int32_t world_x, int32_t world_y, int32_t world_z,
                                 const ColumnSample& column, float weirdness,
                                 float weirdness_size) const;

    // -------------------------------------------------------------------------
    // Per-column terrain evaluation 
    // -------------------------------------------------------------------------
    ColumnSample sample_column(int32_t world_x, int32_t world_z) const;
    // The shaped-column stack with caller-supplied blended amplification —
    // the public overloads differ only in where `blended` comes from.
    ShapedColumn sample_shaped_column(int32_t world_x, int32_t world_z,
                                      const BiomeAmplification& blended) const;
    // Column evaluation from the land-shape fields a caller already sampled
    // (lattice-interpolated by generate_chunk, per-call bilinear elsewhere).
    ColumnSample sample_column_from_land(float land_height, float hilliness,
                                         float mountain, float desert,
                                         float arid,
                                         float temperature, float humidity) const;
    // The biome a column belongs to, and the height that decides it. One
    // rule, read by the generator's own column sample and by the locator's
    // cheap probe, so a search cannot disagree with the terrain it points at.
    struct ColumnBiome {
        BiomeType biome;
        float height;
    };
    ColumnBiome column_biome(float hilliness, float land_height,
                             float mountain, float arid,
                             float temperature, float humidity) const;

    // -------------------------------------------------------------------------
    // Material pass
    //
    // Fills the dense block buffer from the finished density field: per-column
    // surface skins first (the placement rules — underwater sand/gravel,
    // steep stone, beach, snow, grass over dirt — live in
    // chunk_generator_materials.cpp), then the voxel pass. density_y_bias is
    // DENSITY_PAD_BOTTOM: density row 0 sits that many blocks below the
    // chunk's bottom edge. neighbor_surfaces is the (CHUNK_WIDTH+2R) x
    // (CHUNK_DEPTH+2R) grid of resolved neighbour surface heights the
    // steepness test reads, indexed by chunk-local coordinate + STEEP_RADIUS.
    // -------------------------------------------------------------------------
    void materialize_chunk_blocks(BlockID* dense_buffer,
                                  const ChunkColumn (&columns)[CHUNK_WIDTH][CHUNK_DEPTH],
                                  const float* density_buffer,
                                  int32_t density_stride_y,
                                  int32_t density_y_bias,
                                  const int32_t (&neighbor_surfaces)[CHUNK_WIDTH + 2 * STEEP_RADIUS]
                                                               [CHUNK_DEPTH + 2 * STEEP_RADIUS],
                                  int32_t world_x_start, int32_t world_y_start,
                                  int32_t world_z_start,
                                  int32_t top_wy, float sea_level) const;

    // Whether the water surface at a column freezes: `depth` is the
    // column's water depth (water_top - terrain height); shallow water
    // freezes, deep water stays liquid, with a noise-broken warm edge
    // (body in chunk_generator_materials.cpp).
    bool water_freezes(int32_t wx, int32_t wz, float temperature,
                       int32_t depth) const;

    // The per-column density fill shared by generate_chunk and
    // compute_apron_surfaces — one implementation so an apron column's
    // density is bit-identical to the same column inside its own chunk.
    // lattice_origin_x/z is the world coordinate of stored node (0, *, 0):
    // callers pass one SHAPE_LATTICE_SPACING left of the chunk origin so the
    // apron ring's nodes land at non-negative indices. band_y0 is the world y
    // of density row 0. Body in chunk_generator_inline.hpp.
    void fill_density_column(const ColumnSample& column, const ShapeEnvelope& env,
                             int32_t world_x, int32_t world_z,
                             int32_t lattice_origin_x, int32_t lattice_origin_z,
                             int32_t band_y0,
                             const float* lattice, int32_t lattice_y, int32_t lattice_z,
                             float* out, int32_t out_stride, int32_t stride_y) const;

    // Resolves the surface height of every column in the STEEP_RADIUS apron
    // around the chunk — the ring the steepness test reads across chunk
    // edges. Interior cells are already filled by the caller from the chunk's
    // own surface pass; this fills only the exterior ring, evaluating each
    // apron column's density exactly as its own chunk will (same column
    // sample, same world-aligned shape lattice), so the surfaces agree
    // bit-for-bit with what the neighbour chunk computes. grid index [a][b]
    // is world column (world_x_start - STEEP_RADIUS + a, ... + b);
    // lattice_origin_x/z and band_y0 are the shape-lattice and density-band
    // origins generate_chunk used (one spacing left of the chunk, pad-bottom
    // below its bottom edge).
    void compute_apron_surfaces(
        int32_t (&surfaces)[CHUNK_WIDTH + 2 * STEEP_RADIUS]
                           [CHUNK_DEPTH + 2 * STEEP_RADIUS],
        const ChunkGeneratorLattice& lattice,
        const float* shape_lattice, int32_t lattice_y, int32_t lattice_z,
        int32_t lattice_origin_x, int32_t lattice_origin_z,
        int32_t band_y0,
        int32_t world_x_start, int32_t world_z_start) const;

public:
    // -------------------------------------------------------------------------
    // Fast chunk content estimation (for surface-aware generation)
    // -------------------------------------------------------------------------
    struct HeightRange {
        float min_h = 0.0f;
        float max_h = 0.0f;
float max_water_h = -1.0f;
    };
    HeightRange get_chunk_height_range(int32_t chunk_x, int32_t chunk_z) const;

    // Bounds how far the 3D shape can push the real surface from the macro
    // heightmap: the widest surface band in the biome config, plus slack.
    // Every height range is padded by this, and the fully-above/below chunk
    // fast paths trust it, so it must never be smaller than the largest
    // per-column shape_envelope().band_outer. Neutral config (every
    // weirdness_size = 1.0) gives SURFACE_BAND_OUTER + slack = 30. A squished
    // world replaces it with the squish band (see terrain_squish.hpp), which is
    // what keeps every height range inside the one slice. Body in
    // chunk_generator_inline.hpp.
    [[nodiscard]] float density_margin() const;

    // -------------------------------------------------------------------------
    // Fast uniform-chunk fill (all air / all bedrock / all solid subsurface)
    // -------------------------------------------------------------------------
    // Uses this generator's configured params / biome config, so callers that
    // keep a configured instance (the worker's thread-local generator) get the
    // fast paths without constructing a fresh generator per chunk. Shared with
    // the generation worker (ChunkWorld) so the fully-solid bookkeeping is
    // identical everywhere. Returns true when the chunk was handled by a fast
    // path; false when full generation is required.
    bool generate_fast_path(ChunkData& chunk, int32_t chunk_x, int32_t chunk_y, int32_t chunk_z);
    float sample_continentalness_debug(float x, float z) const;
    ColumnSample sample_column_debug(int32_t world_x, int32_t world_z) const;
    float sample_weirdness_debug(float x, float z) const;
    float sample_temperature_debug(float x, float z) const;
    // Temperature with the height lapse applied — what a column actually
    // feels. sample_temperature_debug is the (x,z) field only.
    float sample_temperature_at_debug(float x, float z, float height) const;
    float sample_humidity_debug(float x, float z) const;
    float sample_hilliness_debug(float x, float z) const;
    float sample_land_shape_debug(float x, float z) const;
    float sample_land_shape_lattice_debug(int32_t chunk_x, int32_t chunk_z,
                                          int32_t wx, int32_t wz) const;
    float sample_hilliness_lattice_debug(int32_t chunk_x, int32_t chunk_z,
                                         int32_t wx, int32_t wz) const;
    BiomeAmplification blend_amplification_debug(int32_t world_x, int32_t world_z) const;
    BiomeAmplification blend_amplification_lattice_debug(int32_t chunk_x, int32_t chunk_z,
                                                         int32_t wx, int32_t wz) const;
    BiomeType biome_from_climate_debug(float temperature, float humidity, float cont) const;
    ChunkGenerator(const TerrainParams& p = TerrainParams());
    BiomeType get_biome(int32_t world_x, int32_t world_z) const;
    // The biome rule alone, without the rest of the column: no density, lake or
    // material work. This is the biome search's unit of work, and not much cheaper
    // than sample_column - the climate and macro surface are nearly all of a
    // column's cost - but it is the right unit, because nothing below it can
    // change the answer.
    BiomeType classify_biome(int32_t world_x, int32_t world_z) const;
    float get_terrain_height(int32_t world_x, int32_t world_z) const;

    // What a search cost and how it ended: gave_up means its budget (or a cancel)
    // stopped it before the radius was covered.
    struct BiomeSearchReport {
        int32_t probes = 0;
        int32_t reached_blocks = 0;  // Chebyshev distance actually covered
        bool gave_up = false;
    };
    // Searches outward from (center_x, center_z) for the nearest column whose
    // biome is `target`, within max_radius_blocks: 16-block rings walked outward
    // with an early exit, then a fine 4-block scan of the hit's neighbourhood. A
    // center that already is the target is the patch underfoot, not an answer, so
    // the search floods it (bounded) and skips it. A miss is the expensive case,
    // so the walk stops at a probe/time budget and reports gave_up rather than
    // running on; `cancel` (polled per probe) ends it sooner. Fills out_x / out_z
    // and out_height (the column's macro surface height, the sea bed for ocean).
    bool find_nearest_biome(BiomeType target, int32_t center_x, int32_t center_z,
                            int32_t max_radius_blocks, int32_t& out_x, int32_t& out_z,
                            float& out_height, BiomeSearchReport* report = nullptr,
                            const std::atomic<bool>* cancel = nullptr) const;

    // Signed density at a world point (macro surface + 3D deformation).
    // >0 solid, <=0 air. Unlike the cached-weirdness overload used by the
    // chunk generator, this recomputes the weirdness mask per call (scaled by
    // the column's effective amplification: its own biome's knobs when the
    // blend radius is 0, the blended field on land otherwise). Body in
    // chunk_generator_inline.hpp.
    float sample_terrain_density(int32_t world_x, int32_t world_y, int32_t world_z,
                                 const ColumnSample& column) const;

    // A column's whole density context after ONE pass through the
    // climate/blend/weirdness stack: the column sample plus the cached
    // constants sample_shaped_density reuses per call. `band_outer` is the
    // ±range around sample.height that contains the real surface: this
    // column's own shape-envelope outer band plus the same slack
    // find_surface_y scans with, tighter than density_margin()'s global
    // worst case.
    struct ShapedColumn {
        ColumnSample sample{};
        float weirdness = 0.0f;
        float weirdness_size = 1.0f;
        float band_outer = 0.0f;
    };

    // Everything find_surface_y derives before its scan, evaluated once. The
    // preamble is deliberately the same call sequence find_surface_y uses, so
    // a march over sample_shaped_density agrees with the rigorous search.
    ShapedColumn sample_shaped_column(int32_t world_x, int32_t world_z) const;

    // Density at a world point against a ShapedColumn: one shape-lattice eval
    // per call, no climate work — the per-sample cost of a surface march.
    // Body in chunk_generator_inline.hpp.
    float sample_shaped_density(int32_t world_x, int32_t world_y, int32_t world_z,
                                const ShapedColumn& column) const;

    // Real topmost air-to-solid transition for a column. The macro heightmap
    // surface is not the actual surface once 3D shaping can push terrain above
    // or below it — used for player spawning and structure placement.
    int32_t find_surface_y(int32_t world_x, int32_t world_z) const;
    float quick_height_estimate(int32_t world_x, int32_t world_z) const;

    // -------------------------------------------------------------------------
    // Per-column data used during chunk generation (replaces 7 separate arrays)
    // -------------------------------------------------------------------------
    struct ChunkColumn {
        ColumnSample sample{};   // full macro column sample (height/water/land/hilliness)
        int32_t height = 0;
        BiomeType biome = BiomeType::Hills;
        int32_t water_level = -1;
        bool near_water = false;
        float weirdness = 0.0f;  // cached 3D-shaping mask for this column
        float weirdness_size = 1.0f;  // cached shape envelope scale (1.0 = neutral)
        int32_t surface_y = -1;  // topmost density surface in the padded band, -1 if none
    };

    // Cross-chunk block writer callback type
    using CrossChunkWriter = std::function<void(int32_t, int32_t, int32_t, BlockID)>;

    // -------------------------------------------------------------------------
    // Main generation entry point
    // -------------------------------------------------------------------------
    void generate_chunk(ChunkData& chunk, int32_t chunk_x, int32_t chunk_y, int32_t chunk_z,
                        const CrossChunkWriter& cross_writer = nullptr, bool vegetation_enabled = true);
    void set_params(const TerrainParams& p);
    const TerrainParams& get_params() const;
    void set_biome_config(const BiomeConfig& config);
    const BiomeConfig& get_biome_config() const;
    void set_vegetation_config(const VegetationConfig& config);
    const VegetationConfig& get_vegetation_config() const;

    static PerformanceTimer& get_perf_timer() {
        return perf_timer;
    }
};

} // namespace VoxelEngine

// Out-of-class `inline` bodies for the density/sampling members declared in
// chunk_generator.hpp: the shape-field samplers, both density overloads, the
// shaped-column density and density_margin. Included at the bottom so the
// definitions see a complete ChunkGenerator; `inline` keeps them exactly as
// inlinable as the in-class bodies they replace. Never include it anywhere
// else.
#include "worldgen/chunk_generator_inline.hpp"

#endif // FARLANDS_CHUNK_GENERATOR_HPP
