#ifndef FARLANDS_ENGINE_REPORT_TYPES_HPP
#define FARLANDS_ENGINE_REPORT_TYPES_HPP

// The readouts `VoxelEngineController` hands back, as data.
//
// They were `godot::Dictionary`; a Dictionary is the engine's type, so it cannot
// live in a header that `scons enginefree` holds. Each struct below has ONE FIELD
// PER DICTIONARY KEY the code used to write, named exactly as the key was, with the
// same type (a count is int64_t, a duration in milliseconds is double, a text value
// is std::string). The bindings build the identical Dictionaries from these, and
// because the field names are the key names, a dropped key is a compile error there
// rather than a probe that silently reads null.
//
// Two of the four readouts are not structs of their own: the far field answers in
// `lod::ColumnDebug` and `lod::WaterHeightsDebug` (src/lod/lod_debug_types.hpp), and
// the region spike already has its struct in the mesh layer. They are named here so a
// caller has one header to include.

#include "core/base_types.hpp"
#include "lod/lod_debug_types.hpp"
#include "mesh/mesh_pending_stats.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace VoxelEngine {

// A blob of bytes, borrowed. The in-engine form of `godot::PackedByteArray`.
//
// It is not `std::span`: that is C++20 and the fuzz leg pins -std=c++17, so the same
// thing is written as a pointer and a count. Neither side owns anything and a caller
// with a PackedByteArray passes `.ptr()` as it already did.
// It answers `data()` and `size()` like a span, so a body written against one reads the
// same after the swap.
class ByteView {
public:
    ByteView() = default;
    ByteView(const uint8_t* d, std::size_t n) : data_(d), size_(n) {}
    [[nodiscard]] const uint8_t* data() const { return data_; }
    [[nodiscard]] std::size_t size() const { return size_; }
    [[nodiscard]] bool empty() const { return size_ == 0; }

private:
    const uint8_t* data_ = nullptr;
    std::size_t size_ = 0;
};

// The options a paste or a preview is asked for, one field per key the options
// Dictionary was read with. Converted into `schematic::PasteOptions` on the way in,
// which stays the planner's own type: this is the boundary's shape, not a second
// copy of the planner's contract.
struct PasteOptions {
    bool fluids = false;         // "fluids"
    bool substitutes = true;     // "substitutes"
    bool replace_solid = false;  // "replace_solid"
    bool write_air = false;      // "write_air"
    int64_t max_cells = 0;       // "max_cells", 0 = no cap
    int64_t preview_cells = 20000;  // "preview_cells", preview only
};

// The plan's own counters, the same ten keys every paste-shaped readout carries.
struct PlanCounters {
    int64_t planned = 0;
    int64_t placed = 0;
    int64_t substituted = 0;
    int64_t stilled = 0;
    int64_t declined_fluid = 0;
    int64_t declined_substitute = 0;
    int64_t skipped = 0;
    int64_t unknown = 0;
    int64_t unresolved = 0;
    int64_t air_ignored = 0;
};

// "min"/"max" were written only when the volume was non-empty; `valid` is that
// condition, because a caller that read the keys' absence as "no box" must keep
// reading it the same way.
struct PasteBox {
    bool valid = false;
    int32_t min_x = 0;
    int32_t min_y = 0;
    int32_t min_z = 0;
    int32_t max_x = 0;
    int32_t max_y = 0;
    int32_t max_z = 0;
};

// What `paste_schematic_bytes` writes: the file's shape, the plan's counters and
// what the world took, which can disagree and both matter to the caller.
struct PasteReport {
    bool ok = false;
    std::string error;
    int32_t file_width = 0;
    int32_t file_height = 0;
    int32_t file_length = 0;
    std::string format;
    int32_t format_version = 0;
    PlanCounters counters;
    int64_t cells = 0;
    int64_t replaced = 0;
    int64_t covered = 0;
    int64_t unchanged = 0;
    int64_t unloaded_chunks = 0;
    int64_t chunks = 0;
    int64_t undo_cells = 0;
    int64_t pending_cells = 0;
    bool pending = false;
    int64_t queued_chunks = 0;
    PasteBox box;
};

// What a file is, without writing anything.
struct SchematicInfo {
    bool ok = false;
    std::string error;
    int32_t file_width = 0;
    int32_t file_height = 0;
    int32_t file_length = 0;
    std::string format;
    int32_t format_version = 0;
    int64_t data_version = 0;
    std::string container;
    std::string data_layout;
    bool has_offset = false;
    int32_t offset[3] = {0, 0, 0};
    int64_t palette_states = 0;
    int64_t non_air_cells = 0;
    int64_t tile_entities = 0;
    int64_t entities = 0;
    PlanCounters counters;
    PasteBox box;
};

// The plan anchored, plus the strided cells a preview draws: four int32 per cell
// (x, y, z, block id) and twelve floats per cell (the unit instance transform that
// `render::pack_unit_instance_transform` writes), so nothing in the caller has to
// reassemble a packed array.
struct SchematicPreview {
    bool ok = false;
    std::string error;
    std::string format;
    int32_t file_width = 0;
    int32_t file_height = 0;
    int32_t file_length = 0;
    PlanCounters counters;
    std::vector<int32_t> cells;
    std::vector<float> transforms;
    int64_t cells_returned = 0;
    bool cells_sampled = false;
    PasteBox box;
};

// What `undo_paste` did: a revert can come up short when the outer cells streamed
// out since the paste, which is a partial undo to report, not a failure.
struct PasteUndoReport {
    bool ok = false;
    std::string error;
    int64_t cells = 0;
    int64_t chunks = 0;
    int64_t unchanged = 0;
    int64_t out_of_bounds = 0;
    int64_t unloaded = 0;
    int64_t remaining = 0;
};

// The live state of a paste that is waiting for its chunks. "active" was the only
// key written when there was no job, so `active` false means every other field is
// meaningless rather than zero.
struct PendingPasteReport {
    bool active = false;
    int64_t remaining_cells = 0;
    int64_t requested_chunks = 0;
    int64_t cells_written = 0;
    int64_t planned = 0;
    int64_t chunks_touched = 0;
    double waited_ms = 0.0;
};

// The one-shot report of the last paste job, consumed by reading it.
struct PasteCompletionReport {
    bool ready = false;
    int64_t cells = 0;
    int64_t chunks = 0;
    double waiting_ms = 0.0;
    bool abandoned = false;
    int64_t leftover_cells = 0;
    int64_t unchanged = 0;
    int64_t covered = 0;
    int64_t out_of_bounds = 0;
    int64_t planned = 0;
};

// The far field's own numbers, one field per key of the stats Dictionary.
struct LodGridStatsReport {
    bool enabled = false;
    int64_t tiles = 0;
    int64_t built = 0;
    int64_t dropped = 0;
    int64_t failed = 0;
    int64_t uploads = 0;
    int64_t quads = 0;
    int64_t columns_sampled = 0;
    int64_t cache_hits = 0;
    double merge_ms = 0.0;
    int32_t spacing = 0;
    int32_t outer_spacing = 0;
    float outer_radius = 0.0f;
    int32_t straddling_tiles = 0;
    float clip_radius = 0.0f;
    int64_t draw_calls = 0;
    int64_t vertices = 0;
    double last_build_ms = 0.0;
    double last_schedule_ms = 0.0;
};

// The spike readout is the mesh layer's own struct, already one field per key
// (src/mesh/mesh_pending_stats.hpp, and the key list lives in
// mesh_manager_binding.cpp). Aliased rather than copied, so there is one definition.
using RegionSpikeReport = RegionSpikeStats;

} // namespace VoxelEngine

#endif // FARLANDS_ENGINE_REPORT_TYPES_HPP
