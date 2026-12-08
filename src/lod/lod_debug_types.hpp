#ifndef FARLANDS_LOD_DEBUG_TYPES_HPP
#define FARLANDS_LOD_DEBUG_TYPES_HPP

// The far field's two probe readouts as data, not as an engine Dictionary.
//
// `LodGrid::debug_column` and `debug_water_heights` answer questions a frame cannot:
// what the sampler gives one column, and where the water quads that have been built
// actually sit in Y beside the world's own sea level. The answers used to be the
// engine's own dictionary type, which put a Godot type in the grid's header for the
// sake of two probes; they are plain structs now, and the adapter in
// `engine/voxel_engine_lod_grid.cpp` converts each one to the same Dictionary the
// probes already read, field for field.
//
// Field names are the Dictionary's keys, so the conversion is mechanical and a
// missing field is a compile error rather than a probe that silently reports nothing.

#include <cstdint>
#include <map>

namespace VoxelEngine {
namespace lod {

// One column, sampled exactly as a tile build samples it, beside the terrain rule
// that turned the sample into a cell: the three numbers that decide a column's water
// level (configured, squished, and whether the squish is on) are reported next to the
// answer they produced.
struct ColumnDebug {
    int32_t x = 0;
    int32_t z = 0;
    int32_t biome = 0;
    float column_height = 0.0f;
    float water_level = 0.0f;
    bool flooded = false;
    int32_t surface_y = 0;
    float sample_height = 0.0f;
    float sample_water = 0.0f;
    int32_t sample_layer = 0;
    float sea_level = 0.0f;
    float effective_sea_level = 0.0f;
    bool squish_enabled = false;
    int32_t squish_slice = 0;
    int32_t squish_span = 0;
};

// Where the built water actually is. `histogram` is world Y rounded to blocks (a
// sheet at one level is one bar, a sheet that took the terrain's heights is a spread),
// and `levels` is the same figures per spacing level, because the levels sample at
// different spacings and a difference between them is a difference in the sampler.
struct WaterHeightsDebug {
    struct Level {
        int32_t water_quads = 0;
        float min_y = 0.0f;
        float max_y = 0.0f;
    };

    int32_t tiles_with_geometry = 0;
    int32_t tiles_with_water = 0;
    int32_t water_vertices = 0;
    int32_t terrain_vertices = 0;
    float water_min_y = 0.0f;
    float water_max_y = 0.0f;
    float terrain_min_y = 0.0f;
    float terrain_max_y = 0.0f;
    std::map<int32_t, int32_t> histogram;
    std::map<int32_t, Level> levels;
    float sea_level = 0.0f;
    float effective_sea_level = 0.0f;
    bool squish_enabled = false;
    int32_t underwater_layer = 0;
    int32_t water_layer = 0;
    float player_y = 0.0f;
    int32_t inner_radius_blocks = 0;
    int32_t outer_radius_blocks = 0;
};

} // namespace lod
} // namespace VoxelEngine

#endif // FARLANDS_LOD_DEBUG_TYPES_HPP
