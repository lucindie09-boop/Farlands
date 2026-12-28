#ifndef FARLANDS_ERODED_FIELD_HPP
#define FARLANDS_ERODED_FIELD_HPP

#include <cstdint>
#include <vector>

namespace VoxelEngine {

// World scale of one field cell, in blocks. The bake cache and the chunk
// generator's samplers share this constant so a baked field lines up with
// chunk coordinates (4 blocks/cell puts continent spacing at ~3400 blocks).
inline constexpr int32_t kErodedCellBlocks = 4;
// The field's sea level in its own 0..1 units (matches eroded_detail::kSeaLevel).
inline constexpr float kErodedSeaLevel = 0.38f;

// One baked macro-terrain field: the output of the global erosion pipeline
// (continents and belts, stream-power carving, droplet erosion, wind climate,
// glacial scouring, water balance). Every channel is a row-major grid of
// `size * size` cells; the cell is the unit the whole pipeline works in, and
// bilinear sampling between cells is the caller's job (see sample_channel).
struct ErodedField {
    int32_t size = 0;
    int64_t origin_x = 0;        // world coordinates of cell (0,0)
    int64_t origin_z = 0;
    std::vector<float> height;       // ground height, 0..1
    std::vector<float> water;        // lake surface height, 0 = no lake
    std::vector<float> flow;         // river discharge per cell
    std::vector<float> area;         // catchment size per cell
    std::vector<float> temperature;  // 0..1, cold north to hot south
    std::vector<float> wetness;      // 0..1
    std::vector<uint8_t> salt;       // 0 = none, 1 = salt lake, 2 = dry salt pan
    std::vector<int32_t> down;       // receiving cell after basin rerouting, -1 = outlet
};

// Runs the whole pipeline once for the given seed, grid size and world origin.
// `origin_x`/`origin_z` are the world coordinates of cell (0,0); every noise
// read and deterministic jitter is seeded from world coordinates, so two
// overlapping grids agree on their shared cells and a caller can bake a
// core+halo window per macro-region and serve only the core. Deterministic:
// the same seed, size and origin always produce the same field. `size` is in
// cells. Callers that need clean edges should bake with a halo of at least
// 768 cells (the climate pass looks up to 512 cells upwind) and never read
// the outer rim.
[[nodiscard]] ErodedField bake_eroded_field(uint32_t seed, int32_t size,
                                            int64_t origin_x = 0,
                                            int64_t origin_z = 0);

// Bilinear sample of one channel at fractional cell coordinates (fx, fy),
// clamped to the grid like the pipeline's own edge handling. `channel` must
// hold size*size entries.
[[nodiscard]] float sample_channel(const std::vector<float>& channel, int32_t size,
                                   float fx, float fy);

} // namespace VoxelEngine

#endif // FARLANDS_ERODED_FIELD_HPP
