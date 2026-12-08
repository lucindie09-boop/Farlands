#ifndef FARLANDS_ENGINE_REPORT_DICTIONARIES_HPP
#define FARLANDS_ENGINE_REPORT_DICTIONARIES_HPP

// The adapter for the controller's readouts: `src/engine` hands back plain structs
// (engine/engine_report_types.hpp) and the probes still read Dictionaries, because a
// GDScript probe cannot see a C++ struct.
//
// One function per struct, one line per field, and the field names ARE the key names
// (that is how the structs were built), so a dropped key is a missing line here rather
// than a probe that silently reads null.
//
// Engine-side only: nothing under src/engine includes this.

#include "engine/engine_report_types.hpp"

#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector3i.hpp>

#include <cstdint>
#include <cstring>

namespace VoxelEngine {
namespace report {

// The ten counters every paste-shaped readout carries, written FLAT into the same
// Dictionary: that is the shape the probes already read.
inline void put_counters(godot::Dictionary& out, const PlanCounters& c) {
    out["planned"] = static_cast<int64_t>(c.planned);
    out["placed"] = static_cast<int64_t>(c.placed);
    out["substituted"] = static_cast<int64_t>(c.substituted);
    out["stilled"] = static_cast<int64_t>(c.stilled);
    out["declined_fluid"] = static_cast<int64_t>(c.declined_fluid);
    out["declined_substitute"] = static_cast<int64_t>(c.declined_substitute);
    out["skipped"] = static_cast<int64_t>(c.skipped);
    out["unknown"] = static_cast<int64_t>(c.unknown);
    out["unresolved"] = static_cast<int64_t>(c.unresolved);
    out["air_ignored"] = static_cast<int64_t>(c.air_ignored);
}

// "min"/"max" were written only when the volume was non-empty, and a caller reads
// their absence as "no box", so `valid` gates them.
inline void put_box(godot::Dictionary& out, const PasteBox& box) {
    if (!box.valid) return;
    out["min"] = godot::Vector3i(box.min_x, box.min_y, box.min_z);
    out["max"] = godot::Vector3i(box.max_x, box.max_y, box.max_z);
}

inline godot::Dictionary to_dictionary(const PasteReport& r) {
    godot::Dictionary out;
    out["ok"] = r.ok;
    if (!r.error.empty()) out["error"] = godot::String(r.error.c_str());
    out["file_width"] = r.file_width;
    out["file_height"] = r.file_height;
    out["file_length"] = r.file_length;
    out["format"] = godot::String(r.format.c_str());
    out["format_version"] = r.format_version;
    put_counters(out, r.counters);
    out["cells"] = static_cast<int64_t>(r.cells);
    out["replaced"] = static_cast<int64_t>(r.replaced);
    out["covered"] = static_cast<int64_t>(r.covered);
    out["unchanged"] = static_cast<int64_t>(r.unchanged);
    out["unloaded_chunks"] = static_cast<int64_t>(r.unloaded_chunks);
    out["chunks"] = static_cast<int64_t>(r.chunks);
    out["undo_cells"] = static_cast<int64_t>(r.undo_cells);
    out["pending_cells"] = static_cast<int64_t>(r.pending_cells);
    out["pending"] = r.pending;
    out["queued_chunks"] = static_cast<int64_t>(r.queued_chunks);
    put_box(out, r.box);
    return out;
}

inline godot::Dictionary to_dictionary(const SchematicInfo& r) {
    godot::Dictionary out;
    out["ok"] = r.ok;
    if (!r.error.empty()) out["error"] = godot::String(r.error.c_str());
    out["file_width"] = r.file_width;
    out["file_height"] = r.file_height;
    out["file_length"] = r.file_length;
    out["format"] = godot::String(r.format.c_str());
    out["format_version"] = r.format_version;
    out["data_version"] = static_cast<int64_t>(r.data_version);
    out["container"] = godot::String(r.container.c_str());
    out["data_layout"] = godot::String(r.data_layout.c_str());
    if (r.has_offset) {
        out["offset"] = godot::Vector3i(r.offset[0], r.offset[1], r.offset[2]);
    }
    out["palette_states"] = static_cast<int64_t>(r.palette_states);
    out["non_air_cells"] = static_cast<int64_t>(r.non_air_cells);
    out["tile_entities"] = static_cast<int64_t>(r.tile_entities);
    out["entities"] = static_cast<int64_t>(r.entities);
    put_counters(out, r.counters);
    put_box(out, r.box);
    return out;
}

inline godot::Dictionary to_dictionary(const SchematicPreview& r) {
    godot::Dictionary out;
    out["ok"] = r.ok;
    if (!r.error.empty()) out["error"] = godot::String(r.error.c_str());
    out["format"] = godot::String(r.format.c_str());
    out["file_width"] = r.file_width;
    out["file_height"] = r.file_height;
    out["file_length"] = r.file_length;
    put_counters(out, r.counters);
    // The cells stay one packed buffer of four int32 (x, y, z, block id) and the
    // transforms one packed array of twelve floats per cell, exactly as the engine
    // used to hand them over: one upload, no per-cell Variant.
    godot::PackedByteArray cells;
    cells.resize(static_cast<int64_t>(r.cells.size() * sizeof(int32_t)));
    if (!r.cells.empty()) {
        std::memcpy(cells.ptrw(), r.cells.data(), r.cells.size() * sizeof(int32_t));
    }
    out["cells"] = cells;
    godot::PackedFloat32Array transforms;
    transforms.resize(static_cast<int64_t>(r.transforms.size()));
    if (!r.transforms.empty()) {
        std::memcpy(transforms.ptrw(), r.transforms.data(),
                    r.transforms.size() * sizeof(float));
    }
    out["transforms"] = transforms;
    out["cells_returned"] = static_cast<int64_t>(r.cells_returned);
    out["cells_sampled"] = r.cells_sampled;
    put_box(out, r.box);
    return out;
}

inline godot::Dictionary to_dictionary(const PasteUndoReport& r) {
    godot::Dictionary out;
    out["ok"] = r.ok;
    if (!r.error.empty()) out["error"] = godot::String(r.error.c_str());
    out["cells"] = static_cast<int64_t>(r.cells);
    out["chunks"] = static_cast<int64_t>(r.chunks);
    out["unchanged"] = static_cast<int64_t>(r.unchanged);
    out["out_of_bounds"] = static_cast<int64_t>(r.out_of_bounds);
    out["unloaded"] = static_cast<int64_t>(r.unloaded);
    out["remaining"] = static_cast<int64_t>(r.remaining);
    return out;
}

inline godot::Dictionary to_dictionary(const PendingPasteReport& r) {
    godot::Dictionary out;
    out["active"] = r.active;
    if (!r.active) return out;
    out["remaining_cells"] = static_cast<int64_t>(r.remaining_cells);
    out["requested_chunks"] = static_cast<int64_t>(r.requested_chunks);
    out["cells_written"] = static_cast<int64_t>(r.cells_written);
    out["planned"] = static_cast<int64_t>(r.planned);
    out["chunks_touched"] = static_cast<int64_t>(r.chunks_touched);
    out["waited_ms"] = r.waited_ms;
    return out;
}

inline godot::Dictionary to_dictionary(const PasteCompletionReport& r) {
    godot::Dictionary out;
    if (!r.ready) return out;
    out["cells"] = static_cast<int64_t>(r.cells);
    out["chunks"] = static_cast<int64_t>(r.chunks);
    out["waiting_ms"] = r.waiting_ms;
    out["abandoned"] = r.abandoned;
    out["leftover_cells"] = static_cast<int64_t>(r.leftover_cells);
    out["unchanged"] = static_cast<int64_t>(r.unchanged);
    out["covered"] = static_cast<int64_t>(r.covered);
    out["out_of_bounds"] = static_cast<int64_t>(r.out_of_bounds);
    out["planned"] = static_cast<int64_t>(r.planned);
    return out;
}

inline godot::Dictionary to_dictionary(const LodGridStatsReport& r) {
    godot::Dictionary out;
    out["enabled"] = r.enabled;
    out["tiles"] = static_cast<int64_t>(r.tiles);
    out["built"] = static_cast<int64_t>(r.built);
    out["dropped"] = static_cast<int64_t>(r.dropped);
    out["failed"] = static_cast<int64_t>(r.failed);
    out["uploads"] = static_cast<int64_t>(r.uploads);
    out["quads"] = static_cast<int64_t>(r.quads);
    out["columns_sampled"] = static_cast<int64_t>(r.columns_sampled);
    out["cache_hits"] = static_cast<int64_t>(r.cache_hits);
    out["merge_ms"] = r.merge_ms;
    out["spacing"] = r.spacing;
    out["outer_spacing"] = r.outer_spacing;
    out["outer_radius"] = r.outer_radius;
    out["straddling_tiles"] = r.straddling_tiles;
    out["clip_radius"] = r.clip_radius;
    out["draw_calls"] = static_cast<int64_t>(r.draw_calls);
    out["vertices"] = static_cast<int64_t>(r.vertices);
    out["last_build_ms"] = r.last_build_ms;
    out["last_schedule_ms"] = r.last_schedule_ms;
    return out;
}

inline godot::Dictionary to_dictionary(const RegionSpikeStats& r) {
    godot::Dictionary out;
    out["regions"] = static_cast<int64_t>(r.regions);
    out["regions_seen"] = static_cast<int64_t>(r.regions_seen);
    out["max_members"] = static_cast<int64_t>(r.max_members);
    out["chunks"] = static_cast<int64_t>(r.chunks);
    out["bytes"] = static_cast<int64_t>(r.bytes);
    out["vertices"] = static_cast<int64_t>(r.vertices);
    out["snapshot_ms"] = r.snapshot_ms;
    out["wait_total_ms"] = r.wait_total_ms;
    out["wait_max_ms"] = r.wait_max_ms;
    out["hold_total_ms"] = r.hold_total_ms;
    out["hold_max_ms"] = r.hold_max_ms;
    out["mesh_ms"] = r.mesh_ms;
    out["mesh_max_ms"] = r.mesh_max_ms;
    return out;
}

inline godot::Dictionary to_dictionary(const lod::ColumnDebug& r) {
    godot::Dictionary out;
    out["x"] = r.x;
    out["z"] = r.z;
    out["biome"] = r.biome;
    out["column_height"] = r.column_height;
    out["water_level"] = r.water_level;
    out["flooded"] = r.flooded;
    out["surface_y"] = r.surface_y;
    out["sample_height"] = r.sample_height;
    out["sample_water"] = r.sample_water;
    out["sample_layer"] = r.sample_layer;
    out["sea_level"] = r.sea_level;
    out["effective_sea_level"] = r.effective_sea_level;
    out["squish_enabled"] = r.squish_enabled;
    out["squish_slice"] = r.squish_slice;
    out["squish_span"] = r.squish_span;
    return out;
}

inline godot::Dictionary to_dictionary(const lod::WaterHeightsDebug& r) {
    godot::Dictionary out;
    out["tiles_with_geometry"] = r.tiles_with_geometry;
    out["tiles_with_water"] = r.tiles_with_water;
    out["water_vertices"] = r.water_vertices;
    out["terrain_vertices"] = r.terrain_vertices;
    out["water_min_y"] = r.water_min_y;
    out["water_max_y"] = r.water_max_y;
    out["terrain_min_y"] = r.terrain_min_y;
    out["terrain_max_y"] = r.terrain_max_y;
    // A sheet at one level is one bar, and a sheet that has taken the terrain's own
    // heights is a spread as wide as the terrain.
    godot::Dictionary bars;
    for (const auto& [y, count] : r.histogram) {
        bars[y] = count;
    }
    out["histogram"] = bars;
    godot::Dictionary per_level;
    for (const auto& [level, figure] : r.levels) {
        godot::Dictionary entry;
        entry["water_quads"] = figure.water_quads;
        entry["min_y"] = figure.min_y;
        entry["max_y"] = figure.max_y;
        per_level[level] = entry;
    }
    out["levels"] = per_level;
    out["sea_level"] = r.sea_level;
    out["effective_sea_level"] = r.effective_sea_level;
    out["squish_enabled"] = r.squish_enabled;
    out["underwater_layer"] = r.underwater_layer;
    out["water_layer"] = r.water_layer;
    out["player_y"] = r.player_y;
    out["inner_radius_blocks"] = r.inner_radius_blocks;
    out["outer_radius_blocks"] = r.outer_radius_blocks;
    return out;
}

// The options Dictionary the schematic calls are handed, as the struct the engine
// now takes. A missing key keeps the struct's default, which is what the old
// `options.get(key, default)` did.
inline PasteOptions paste_options_from_dictionary(const godot::Dictionary& options) {
    PasteOptions out;
    out.fluids = options.get("fluids", out.fluids);
    out.substitutes = options.get("substitutes", out.substitutes);
    out.replace_solid = options.get("replace_solid", out.replace_solid);
    out.write_air = options.get("write_air", out.write_air);
    out.max_cells = static_cast<int64_t>(options.get("max_cells", out.max_cells));
    out.preview_cells = static_cast<int64_t>(options.get("preview_cells", out.preview_cells));
    return out;
}

} // namespace report
} // namespace VoxelEngine

#endif // FARLANDS_ENGINE_REPORT_DICTIONARIES_HPP
