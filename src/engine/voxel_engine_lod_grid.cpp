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

void VoxelEngineController::set_lod_grid_enabled(bool enabled) {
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

LodGridStatsReport VoxelEngineController::get_lod_grid_stats() const {
    // Gather is what refreshes the live counts, so the caller asking for the
    // numbers is the right moment to count them.
    const LodGrid::Stats stats = const_cast<LodGrid&>(lod_grid).gather_stats();
    LodGridStatsReport out;
    out.enabled = stats.enabled;
    out.tiles = static_cast<int64_t>(stats.tiles_live);
    out.built = static_cast<int64_t>(stats.tiles_built);
    out.dropped = static_cast<int64_t>(stats.tiles_dropped);
    out.failed = static_cast<int64_t>(stats.tiles_failed);
    out.uploads = static_cast<int64_t>(stats.uploads);
    out.quads = static_cast<int64_t>(stats.quads);
    // The sampler's cost model, in the one unit that scales it: a column -- and the
    // asks the shared table answered instead of running the sampler again, which is
    // what says whether sharing is working at all.
    out.columns_sampled = static_cast<int64_t>(stats.columns_sampled);
    out.cache_hits = static_cast<int64_t>(stats.cache_hits);
    // What one frame of merging costs, averaged since the last ask: the far field's
    // only main-thread work, and the reason a fill can cost frames while a settled
    // reach costs none.
    out.merge_ms = static_cast<double>(stats.merge_ms_per_frame);
    out.spacing = static_cast<int32_t>(stats.spacing_blocks);
    // What the outer level samples at, and where the horizon is: the two numbers a
    // caller checks to see that the reach is a DISTANCE (the same at every spacing)
    // rather than a quality the spacing knob scales.
    out.outer_spacing = static_cast<int32_t>(stats.outer_spacing_blocks);
    out.outer_radius = static_cast<float>(stats.outer_radius_blocks);
    // The seam with the loaded world, as two numbers a caller can check: tiles
    // that straddle the world's edge (the corners of the tile lattice its disc
    // cannot reach), and the radius those tiles are clipped against in the
    // fragment stage.
    out.straddling_tiles = static_cast<int32_t>(stats.straddling_tiles);
    out.clip_radius = static_cast<float>(stats.clip_radius_blocks);
    // What the far field costs to DRAW: one call per spacing level with geometry,
    // not one per tile. Tiles and vertices are reported beside it because a count
    // of either says nothing about the number that matters in this engine.
    out.draw_calls = static_cast<int64_t>(stats.draw_calls);
    out.vertices = static_cast<int64_t>(stats.vertices);
    out.last_build_ms = static_cast<double>(stats.last_build_ms);
    out.last_schedule_ms = static_cast<double>(stats.last_schedule_ms);
    return out;
}

// The two probe readouts (lod/lod_grid_debug.cpp): what the sampler answers for a
// column, and where the water quads that have been built are. Both are the far
// mode's own data rather than anything the frame shows, which is the point of them
// -- a light blue over far land is either the water sheet in the wrong place or the
// land's quads wearing the water's layer, and no picture separates the two.
//
// The grid answers in plain structs (lod/lod_debug_types.hpp) and so does this: the
// struct's field names are the probe's keys, so the binding that builds the
// Dictionaries cannot drop one without failing to compile.
lod::ColumnDebug VoxelEngineController::debug_lod_grid_column(int32_t x, int32_t z) const {
    return lod_grid.debug_column(x, z);
}

lod::WaterHeightsDebug VoxelEngineController::debug_lod_grid_water() const {
    return lod_grid.debug_water_heights();
}

} // namespace VoxelEngine
