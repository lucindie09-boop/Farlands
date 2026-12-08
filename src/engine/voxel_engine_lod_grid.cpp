// The seed-grid far mode's settings surface (docs/lod-modes.md), kept apart from
// engine/voxel_engine_controller.cpp the way the world config and the paste are:
// the controller owns the grid, this file is what a setting does to it.
//
// The one rule every setter here follows: hand the grid its WHOLE configuration
// before changing what it is asked to do. Sampling happens on worker threads
// holding copies, so a half-applied change would not be drawn wrong once — it
// would be sampled into a tile and kept.

#include "engine/voxel_engine_controller.hpp"

#include "core/chunk_coords.hpp"
#include "lod/lod_debug_types.hpp"

namespace VoxelEngine {
using namespace godot;

void VoxelEngineController::set_lod_grid_enabled(bool enabled) {
    // The material is fetched every time rather than cached: it is the far mode's
    // only render state and it is valid to ask for it whether or not the mode is on.
    // It is set on the presenter, which is what the grid asks for its material id.
    lod_presenter.set_material(
        environment_controller.get_material_manager().get_lod_grid_material());
    // The far mode owns the ring beyond the loaded world and nothing inside it -- the
    // world's DRAWN edge, retained rings included (see world_drawn_radius_blocks).
    lod_grid.set_inner_radius_blocks(world_drawn_radius_blocks(render_distance));
    lod_grid.set_config(seed, world_updater.get_terrain_params(), lod_grid_biomes);
    lod_grid.set_epoch(chunk_world.get_epoch());
    lod_grid.set_enabled(enabled);
    // The world wears the far mode's fog range while the mode is on (see
    // EnvironmentController::set_lod_grid_fog_active): otherwise the loaded chunks
    // fade out at their border and the field that continues them does not.
    environment_controller.set_lod_grid_fog_active(enabled);
}

bool VoxelEngineController::get_lod_grid_enabled() const { return lod_grid.is_enabled(); }

void VoxelEngineController::set_lod_grid_spacing(int32_t blocks) {
    lod_grid.set_base_spacing(blocks);
}

int32_t VoxelEngineController::get_lod_grid_spacing() const { return lod_grid.get_base_spacing(); }

void VoxelEngineController::set_lod_grid_rings(int32_t rings) {
    lod_grid.set_rings_per_level(rings);
}

int32_t VoxelEngineController::get_lod_grid_rings() const {
    return lod_grid.get_rings_per_level();
}

void VoxelEngineController::set_lod_grid_outer_rings(int32_t rings) {
    lod_grid.set_outer_rings(rings);
}

int32_t VoxelEngineController::get_lod_grid_outer_rings() const {
    return lod_grid.get_outer_rings();
}

godot::Dictionary VoxelEngineController::get_lod_grid_stats() const {
    // Gather is what refreshes the live counts, so the caller asking for the
    // numbers is the right moment to count them.
    const LodGrid::Stats stats = const_cast<LodGrid&>(lod_grid).gather_stats();
    Dictionary out;
    out["enabled"] = stats.enabled;
    out["tiles"] = stats.tiles_live;
    out["built"] = stats.tiles_built;
    out["dropped"] = stats.tiles_dropped;
    out["failed"] = stats.tiles_failed;
    out["uploads"] = stats.uploads;
    out["quads"] = stats.quads;
    // The sampler's cost model, in the one unit that scales it: a column -- and the
    // asks the shared table answered instead of running the sampler again, which is
    // what says whether sharing is working at all.
    out["columns_sampled"] = stats.columns_sampled;
    out["cache_hits"] = stats.cache_hits;
    // What one frame of merging costs, averaged since the last ask: the far field's
    // only main-thread work, and the reason a fill can cost frames while a settled
    // reach costs none.
    out["merge_ms"] = stats.merge_ms_per_frame;
    out["spacing"] = stats.spacing_blocks;
    // What the outer level samples at, and where the horizon is: the two numbers a
    // caller checks to see that the reach is a DISTANCE (the same at every spacing)
    // rather than a quality the spacing knob scales.
    out["outer_spacing"] = stats.outer_spacing_blocks;
    out["outer_radius"] = stats.outer_radius_blocks;
    // The seam with the loaded world, as two numbers a caller can check: tiles
    // that straddle the world's edge (the corners of the tile lattice its disc
    // cannot reach), and the radius those tiles are clipped against in the
    // fragment stage.
    out["straddling_tiles"] = stats.straddling_tiles;
    out["clip_radius"] = stats.clip_radius_blocks;
    // What the far field costs to DRAW: one call per spacing level with geometry,
    // not one per tile. Tiles and vertices are reported beside it because a count
    // of either says nothing about the number that matters in this engine.
    out["draw_calls"] = stats.draw_calls;
    out["vertices"] = stats.vertices;
    out["last_build_ms"] = stats.last_build_ms;
    out["last_schedule_ms"] = stats.last_schedule_ms;
    return out;
}

// The two probe readouts (lod/lod_grid_debug.cpp): what the sampler answers for a
// column, and where the water quads that have been built are. Both are the far
// mode's own data rather than anything the frame shows, which is the point of them
// -- a light blue over far land is either the water sheet in the wrong place or the
// land's quads wearing the water's layer, and no picture separates the two.
//
// The grid answers in plain structs now (lod/lod_debug_types.hpp) and the dictionaries
// are built here: the keys are the probe's (probes/probe_lod_grid_water.gd reads every
// one of them), and the struct's field names are the keys, so the two cannot drift
// apart without this file failing to compile.
godot::Dictionary VoxelEngineController::debug_lod_grid_column(int32_t x, int32_t z) const {
    const lod::ColumnDebug column = lod_grid.debug_column(x, z);
    Dictionary out;
    out["x"] = column.x;
    out["z"] = column.z;
    out["biome"] = column.biome;
    out["column_height"] = column.column_height;
    out["water_level"] = column.water_level;
    out["flooded"] = column.flooded;
    out["surface_y"] = column.surface_y;
    out["sample_height"] = column.sample_height;
    out["sample_water"] = column.sample_water;
    out["sample_layer"] = column.sample_layer;
    // The three numbers that decide the water level above, side by side with the
    // answer they produced: the configured level, whether the squish is mapping it,
    // and what those two come to (worldgen/terrain_squish.hpp::sea_level).
    out["sea_level"] = column.sea_level;
    out["effective_sea_level"] = column.effective_sea_level;
    out["squish_enabled"] = column.squish_enabled;
    out["squish_slice"] = column.squish_slice;
    out["squish_span"] = column.squish_span;
    return out;
}

godot::Dictionary VoxelEngineController::debug_lod_grid_water() const {
    const lod::WaterHeightsDebug water = lod_grid.debug_water_heights();
    Dictionary out;
    out["tiles_with_geometry"] = water.tiles_with_geometry;
    out["tiles_with_water"] = water.tiles_with_water;
    out["water_vertices"] = water.water_vertices;
    out["terrain_vertices"] = water.terrain_vertices;
    out["water_min_y"] = water.water_min_y;
    out["water_max_y"] = water.water_max_y;
    out["terrain_min_y"] = water.terrain_min_y;
    out["terrain_max_y"] = water.terrain_max_y;
    // A sheet at one level is one bar, and a sheet that has taken the terrain's own
    // heights is a spread as wide as the terrain.
    Dictionary bars;
    for (const auto& [y, count] : water.histogram) {
        bars[y] = count;
    }
    out["histogram"] = bars;
    Dictionary per_level;
    for (const auto& [level, figure] : water.levels) {
        Dictionary entry;
        entry["water_quads"] = figure.water_quads;
        entry["min_y"] = figure.min_y;
        entry["max_y"] = figure.max_y;
        per_level[level] = entry;
    }
    out["levels"] = per_level;
    // The world's own side of the comparison: the sea level the sampler answers with,
    // the eye the frame would be read from, and the two layers the mode resolved for
    // terrain (underwater) and for the liquid sheet.
    out["sea_level"] = water.sea_level;
    out["effective_sea_level"] = water.effective_sea_level;
    out["squish_enabled"] = water.squish_enabled;
    out["underwater_layer"] = water.underwater_layer;
    out["water_layer"] = water.water_layer;
    out["player_y"] = water.player_y;
    out["inner_radius_blocks"] = water.inner_radius_blocks;
    out["outer_radius_blocks"] = water.outer_radius_blocks;
    return out;
}

} // namespace VoxelEngine
